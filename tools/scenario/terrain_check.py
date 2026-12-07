# SPDX-License-Identifier: BUSL-1.1
# docs/Scenario-rationale.md

import json
import math
import re
from pathlib import Path

import check
import terrain_walk

TRACE = re.compile(r"\[Standin\.Trace\] tick=(\d+) sim_id=(\d+) local=(\d) x=(-?[\d.]+) y=(-?[\d.]+) z=(-?[\d.]+) "
                   r"ground=(-?[\d.]+|none) gx=(-?[\d.]+|NaN|nan) gz=(-?[\d.]+|NaN|nan)")
CHUNK = re.compile(r"\[Terrain\.Chunk\] op=(add|remove) coord=(-?\d+),(-?\d+) slot=(\d+) hash=(0x[0-9a-f]+) tick=(\d+) "
                   r"nearest=(-?[\d.]+)")
GUARD = re.compile(r"\[StaticStream\.Guard\] vMax=([\d.]+) horizontal=([\d.]+) vertical=([\d.]+) tickSeconds=([\d.]+) "
                   r"window=(\d+) lead=(\d+) inputDelay=(\d+) margin=(\d+) remoteHorizon=(\d+) guardTicks=(\d+) "
                   r"bodyRadius=([\d.]+) G=([\d.]+) load=([\d.]+) evict=([\d.]+) target=([\d.]+) evictDelayTicks=(\d+)")
WORLD = re.compile(r"\[Terrain\.World\] role=(\w+) cells=(\d+) spacing=([\d.]+) origin=(-?[\d.]+),(-?[\d.]+)")
RESERVED = re.compile(r"\[Terrain\.World\] role=\w+ .* reserved=(\d+)$")
HORIZON = re.compile(r"\[Terrain\.Horizon\] lead=(\d+) inputDelay=(\d+) configuredLead=(\d+) configuredInputDelay=(\d+)")
OWN = re.compile(r"\[Standin\.Ready\] role=\w+ port=\d+ own_sim_id=(\d+)")

ROOT_TOLERANCE = 0.01
GROUNDED_TOLERANCE = 0.01
SETTLE_METRES = 1.0
SETTLE_LIMIT_TICKS = 600
LANDED_TOLERANCE = 0.02
LANDED_HOLD_TICKS = 30
GROUNDED_AFTER_LANDING_TICKS = 60
DROP_MIN_METRES = 1.5
DROP_LAND_LIMIT_TICKS = 180
MIN_EDGES = 3
MIN_CORNERS = 1
CORNER_WINDOW_TICKS = 60
GUARD_TOLERANCE = 0.002


class Sample:
    def __init__(self, match):
        self.tick = int(match.group(1))
        self.sim_id = int(match.group(2))
        self.local = match.group(3) == "1"
        self.x = float(match.group(4))
        self.y = float(match.group(5))
        self.z = float(match.group(6))
        self.ground = None if match.group(7) == "none" else float(match.group(7))
        self.gx = float(match.group(8))
        self.gz = float(match.group(9))

    def above(self):
        return None if self.ground is None else self.y - self.ground

    def rest_offset(self):
        slope = math.hypot(self.gx, self.gz)
        if not math.isfinite(slope):
            return None
        return terrain_walk.REST_ABOVE_GROUND + terrain_walk.CAPSULE_RADIUS * (math.sqrt(1.0 + slope * slope) - 1.0)


def samples_of(log):
    return [Sample(match) for _, match in log.matching(TRACE)]


def guard_metres(match):
    horizontal, vertical = float(match.group(2)), float(match.group(3))
    tick_seconds = float(match.group(4))
    window, lead, delay, margin = (int(match.group(index)) for index in (5, 6, 7, 8))
    radius = float(match.group(11))
    guard_ticks = window + lead + margin + 2 * (lead + delay)
    return math.hypot(horizontal, vertical) * tick_seconds * guard_ticks + radius


def chunk_of(x, z, origin, chunk_metres):
    return math.floor((x - origin[0]) / chunk_metres), math.floor((z - origin[1]) / chunk_metres)


def crossings(samples, origin, chunk_metres):
    edges, corners, last = 0, 0, None
    changes = []
    for sample in samples:
        coord = chunk_of(sample.x, sample.z, origin, chunk_metres)
        if last is not None and coord != last:
            if coord[0] != last[0] and coord[1] != last[1]:
                corners += 1
            else:
                changes.append((sample.tick, 0 if coord[0] != last[0] else 1))
            edges += 1
        last = coord
    for (tick_a, axis_a), (tick_b, axis_b) in zip(changes, changes[1:]):
        if axis_a != axis_b and tick_b - tick_a <= CORNER_WINDOW_TICKS:
            corners += 1
    return edges, corners


def settled_from(samples, reference):
    for index, sample in enumerate(samples):
        if math.hypot(sample.x - reference[0], sample.z - reference[1]) <= SETTLE_METRES:
            return index
    return None


def landing_index(samples):
    for index in range(len(samples)):
        window = samples[index:index + LANDED_HOLD_TICKS]
        if len(window) < LANDED_HOLD_TICKS:
            return None
        if all(s.above() is not None and s.rest_offset() is not None
               and abs(s.above() - s.rest_offset()) <= LANDED_TOLERANCE for s in window):
            return index
    return None


class TerrainChecker:
    def __init__(self, run_dir):
        self.run_dir = Path(run_dir)
        self.results = []
        self.notes = {}
        run_json = self.run_dir / "run.json"
        self.run = json.loads(run_json.read_text(encoding="utf-8")) if run_json.is_file() else {}
        self.logs = {role: check.Log(self.run_dir / ("%s.log" % role)) for role in terrain_walk.ROLES}
        self.outs = {}
        for role in terrain_walk.ROLES:
            out = self.run_dir / ("%s.out.txt" % role)
            self.outs[role] = out.read_text(encoding="utf-8", errors="replace") if out.is_file() else ""

    def check(self, name, passed, detail):
        self.results.append((name, bool(passed), detail))

    def own_of(self, role):
        found = self.logs[role].matching(OWN)
        return int(found[0][1].group(1)) if found else 0

    def run_checks(self):
        roles = self.run.get("roles", {})
        codes = {role: roles.get(role, {}).get("exit_code") for role in terrain_walk.ROLES}
        self.check("exit-codes", all(code == 0 for code in codes.values()), "exit codes %s" % codes)
        failed = [role for role in terrain_walk.ROLES
                  if "OG_CHECK failed" in self.logs[role].raw or "OG_CHECK failed" in self.outs[role]]
        self.check("no-og-check-failed", not failed, "OG_CHECK failed in %s" % (failed or "no process"))

        guards = {}
        for role in terrain_walk.ROLES:
            found = self.logs[role].matching(GUARD)
            guards[role] = found[0][1] if found else None
        formula = {role: guard_metres(match) for role, match in guards.items() if match is not None}
        logged = {role: float(match.group(12)) for role, match in guards.items() if match is not None}
        guard_ok = len(formula) == len(terrain_walk.ROLES) and all(
            abs(formula[role] - logged[role]) <= GUARD_TOLERANCE for role in formula) \
            and len({match.group(0) for match in guards.values() if match is not None}) == 1
        self.check("guard", guard_ok, "G logged %s, from its inputs %s; one line on every peer" % (
            logged, {role: round(value, 3) for role, value in formula.items()}))
        guard = min(formula.values()) if formula else None
        horizons = self.logs["client1"].matching(HORIZON)
        over = [match.group(0) for _, match in horizons
                if int(match.group(1)) > int(match.group(3)) or int(match.group(2)) > int(match.group(4))]
        measured = (max((int(match.group(1)) for _, match in horizons), default=None),
                    max((int(match.group(2)) for _, match in horizons), default=None))
        self.check("horizon", horizons and not over,
                   "%d client windows; largest lead %s and input delay %s ticks; windows above the configured ones: %s" % (
                       len(horizons), measured[0], measured[1], over[:3]))

        world = self.logs["server"].matching(WORLD)
        cells = int(world[0][1].group(2)) if world else 64
        spacing = float(world[0][1].group(3)) if world else 1.0
        origin = (float(world[0][1].group(4)), float(world[0][1].group(5))) if world else (0.0, 0.0)
        chunk_metres = cells * spacing

        hashes = {}
        slots = {}
        streamed = {}
        rule_r = []
        for role in terrain_walk.ROLES:
            adds = {}
            streamed[role] = 0
            for _, match in self.logs[role].matching(CHUNK):
                coord = (int(match.group(2)), int(match.group(3)))
                if match.group(1) != "add":
                    continue
                adds.setdefault(coord, set()).add(match.group(5))
                slots.setdefault(coord, set()).add(int(match.group(4)))
                nearest = float(match.group(7))
                if int(match.group(6)) > 0:
                    streamed[role] += 1
                if guard is not None and nearest >= 0.0 and nearest <= guard:
                    rule_r.append((role, coord, nearest))
            hashes[role] = adds
        common = set(hashes["server"]) & set(hashes["client1"])
        differing = sorted(coord for coord in common
                           if len(hashes["server"][coord] | hashes["client1"][coord]) != 1)
        self.check("chunk-hashes", common and not differing,
                   "%d coordinates loaded on both peers, %d with differing hashes %s" % (
                       len(common), len(differing), differing[:8]))
        several = sorted((coord, sorted(found)) for coord, found in slots.items() if len(found) != 1)
        reserved = {}
        for role in terrain_walk.ROLES:
            found = self.logs[role].matching(RESERVED)
            reserved[role] = int(found[0][1].group(1)) if found else None
        self.check("chunk-slots", not several and len(set(reserved.values())) == 1,
                   "%d coordinates added on the peers, %d with more than one slot %s; reserved= per peer %s" % (
                       len(slots), len(several), several[:8], reserved))
        self.check("streamed", all(count > 0 for count in streamed.values()),
                   "chunks added after the start set: %s" % streamed)
        self.check("rule-r-inserts", guard is not None and not rule_r,
                   "inserts with a body within G = %s m: %s" % (None if guard is None else round(guard, 3), rule_r[:8]))
        for tag, name in (("[Terrain.Late]", "late"), ("[Terrain.SlotCollision]", "slot-collisions")):
            counts = {role: sum(1 for line in self.logs[role].lines if tag in line.text) for role in terrain_walk.ROLES}
            self.check(name, all(count == 0 for count in counts.values()), "%s lines %s" % (tag, counts))

        own = self.own_of("client1")
        server_trace = [s for s in samples_of(self.logs["server"]) if s.sim_id == own]
        client_trace = [s for s in samples_of(self.logs["client1"]) if s.sim_id == own]
        spawn = (server_trace[0].x, server_trace[0].z) if server_trace else None
        settled = settled_from(client_trace, spawn) if spawn is not None else None
        self.notes["client_settle_samples"] = settled
        self.check("client-settles", settled is not None and settled <= SETTLE_LIMIT_TICKS,
                   "the client's own brawler reaches its spawn (%s) after %s trace samples (the pre-correction pose)" % (
                       spawn, settled))
        checked = {"server": server_trace, "client1": client_trace[settled:] if settled is not None else []}

        for role, trace in checked.items():
            missing = sum(1 for s in trace if s.ground is None)
            centre = [s for s in trace if s.ground is not None and s.y < s.ground - ROOT_TOLERANCE]
            bottom = [s for s in trace if s.ground is not None
                      and s.y - terrain_walk.CAPSULE_HALF_HEIGHT < s.ground - ROOT_TOLERANCE]
            worst = min((s.y - terrain_walk.CAPSULE_HALF_HEIGHT - s.ground for s in trace if s.ground is not None),
                        default=None)
            self.check("no-fall-through:%s" % role, trace and not missing and not centre and not bottom,
                       "%d samples; root below the surface - 1 cm: %d; capsule bottom below it: %d (lowest bottom - "
                       "surface %s m); samples off the terrain %d" % (len(trace), len(centre), len(bottom),
                                                                       None if worst is None else round(worst, 4),
                                                                       missing))

        landed = landing_index(server_trace)
        drop = max((s.above() - s.rest_offset() for s in server_trace[:landed or 0]
                    if s.above() is not None and s.rest_offset() is not None), default=0.0)
        land_tick = server_trace[landed].tick - server_trace[0].tick if landed is not None else None
        self.check("drop", landed is not None and drop >= DROP_MIN_METRES and land_tick <= DROP_LAND_LIMIT_TICKS,
                   "the spawn starts %.3f m above its rest height and lands %s ticks later" % (drop, land_tick))

        for role, trace in checked.items():
            start = landing_index(trace)
            grounded = trace[start + GROUNDED_AFTER_LANDING_TICKS:] if start is not None else []
            errors = [abs(s.above() - s.rest_offset()) for s in grounded
                      if s.above() is not None and s.rest_offset() is not None]
            worst = max(errors, default=None)
            self.check("grounded-height:%s" % role, errors and worst <= GROUNDED_TOLERANCE,
                       "%d grounded samples, largest |height - rest height| %s m (tolerance %s m)" % (
                           len(errors), None if worst is None else round(worst, 4), GROUNDED_TOLERANCE))

        edges, corners = crossings(server_trace, origin, chunk_metres)
        self.check("crossings", edges >= MIN_EDGES and corners >= MIN_CORNERS,
                   "chunk edges crossed %d (at least %d), corners %d (at least %d)" % (edges, MIN_EDGES, corners,
                                                                                    MIN_CORNERS))
        return all(passed for _, passed, _ in self.results)


def main(run_dir):
    checker = TerrainChecker(run_dir)
    passed = checker.run_checks()
    for name, ok, detail in checker.results:
        print("%s %s: %s" % ("PASS" if ok else "FAIL", name, detail))
    rows = {role: check.baseline(checker.logs[role]) for role in terrain_walk.CLIENTS}
    print("baseline (not gated): role seconds windows resims_req/min resims_fin/min corrections/min disagreed/min")
    for role, row in rows.items():
        if row is None:
            print("  %s: no session" % role)
        else:
            print("  %s %.1f %d %.2f %.2f %.2f %.2f" % (role, row["seconds"], row["gate_windows"],
                                                      row["resims_requested_per_minute"],
                                                      row["resims_finished_per_minute"],
                                                      row["corrections_per_minute"], row["disagreed_per_minute"]))
    (checker.run_dir / "baseline.json").write_text(json.dumps({"rows": rows, "notes": checker.notes}, indent=2) + "\n",
                                                   encoding="utf-8")
    print("CHECK %s (%d of %d)" % ("PASSED" if passed else "FAILED", sum(ok for _, ok, _ in checker.results),
                                   len(checker.results)))
    return 0 if passed else 1
