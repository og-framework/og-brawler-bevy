# SPDX-License-Identifier: BUSL-1.1
# docs/Scenario-rationale.md

import json
import math
import re
from pathlib import Path

import check
import duel
import terrain_check
import terrain_walk

WORLD_LINE = re.compile(r"\[Terrain\.World\] role=\w+ .* K=(\d+) slots=(\d+) .* reserved=(\d+)$")
TARGET = re.compile(r"\[Terrain\.Target\] index=(\d+) x=(-?[\d.]+) y=(-?[\d.]+) z=(-?[\d.]+) held=(\d+)")
HIT = re.compile(r"\[Machine\.transition\] id=(\d+) tick=(\d+) (\w+) -> HitFlinch \(inbound hit")
BLOCKED = re.compile(r"\[Machine\.transition\] id=(\d+) tick=(\d+) Attacking -> GuardFlinch \(guard blocked\)")
ATTACK = re.compile(r"\[Machine\.transition\] id=(\d+) tick=(\d+) Idle -> Attacking")
PROJECTILE_SPAWN = re.compile(r"\[Machine\.transition\] id=(\d+) tick=(\d+) (?:Idle|Attacking) -> Attacking "
                              r"\(Hadouken(?: repeat)?, projectile spawn requested\)")
PROJECTILE_END = re.compile(r"\[Projectile\.(lifetime|hit|block|cancel)\] id=(\d+) tick=(\d+) slot (\d+)")
POOL_FULL = re.compile(r"\[Projectile\.poolFull\] id=(\d+) tick=(\d+)")
RINGOUT = re.compile(r"\[Ringout\.death\]")
START = re.compile(r"\[Terrain\.Start\] simId=(\d+) authorityTick=(\d+) predictionTick=(\d+) ageAtGate=(\d+) budget=(\d+) "
                   r"x=(-?[\d.]+) y=(-?[\d.]+) z=(-?[\d.]+) waitedFrames=(\d+) waitedSeconds=(-?[\d.]+)")
REGISTERED = re.compile(r"\[Terrain\.Registered\] simId=(\d+) tick=(\d+) authorityTick=(\d+) age=(\d+) budget=(\d+)")
CLIENT_START = re.compile(r"\[SimHost\.ClientStart\] simId=(\d+) authorityTick=(\d+) waitedSeconds=(-?[\d.]+)")
WAITING = re.compile(r"\[Warning\]\[SimHost\.ClientStart\] simId=(\d+) waits to start")
LANDING = re.compile(r"\[Verbose\]\[ResimProbe\.Landing\] id=(\d+) tick=(\d+) class=(\S+) site=(\S+)")
FINISH = re.compile(r"\[Resim\.Finish\] predictionTick=(\d+)")
CORRECTION = re.compile(r"\[Verbose\]\[DivergenceProbe\.Correction\] id=(\d+) tick=(\d+) class=\S+ correct=(\d+)")
LATE = re.compile(r"\[Terrain\.Late\] coord=(-?\d+),(-?\d+) slot=(\d+) tick=(\d+) nearest=(-?[\d.]+)")
SPAWNED = re.compile(r"\[OgBevy\.Brawler\] spawned sim_id=(\d+)")
STEP = re.compile(r"\[PredictionSimulation\] tick=(\d+) kind=(\w+)")
RESIM_STEP = re.compile(r"\[Resim\.Pre\] tick=(\d+)")
WINDOW_TICK = re.compile(r" tick=(\d+)")
SESSION_STARTED = "[OgBevy.Peer] session started"

DISAGREE_WINDOW_TICKS = 120
STALL_SECONDS = 0.25
DEFAULT_GRID_K = 8
MIN_WALK_EDGES = 3
TASK12_RESIMS_PER_MINUTE = 0.44
TASK12_CORRECTIONS_PER_MINUTE = 3572.0
PROJECTILE_SPAWNS = 1


def chunk_distance(x, z, cx, cz, chunk_metres):
    dx = max(cx * chunk_metres - x, 0.0, x - (cx + 1) * chunk_metres)
    dz = max(cz * chunk_metres - z, 0.0, z - (cz + 1) * chunk_metres)
    return math.hypot(dx, dz)


def start_report(log):
    starts = {}
    for _, match in log.matching(START):
        starts.setdefault(int(match.group(1)), {
            "authorityTick": int(match.group(2)), "budget": int(match.group(5)),
            "x": float(match.group(6)), "y": float(match.group(7)), "z": float(match.group(8)),
            "waitedFrames": int(match.group(9)), "waitedSeconds": float(match.group(10))})
    registered = {}
    for index, line in enumerate(log.lines):
        match = REGISTERED.search(line.text)
        if match:
            registered.setdefault(int(match.group(1)), {
                "line": index, "tick": int(match.group(2)), "authorityTick": int(match.group(3)),
                "age": int(match.group(4)), "budget": int(match.group(5))})
    events = []
    for index, line in enumerate(log.lines):
        landing = LANDING.search(line.text)
        if landing:
            events.append((index, "landing", int(landing.group(1)), int(landing.group(2)), landing.group(4)))
            continue
        finish = FINISH.search(line.text)
        if finish:
            events.append((index, "finish", None, int(finish.group(1)), None))
    corrections = [(int(m.group(1)), int(m.group(2)), int(m.group(3))) for _, m in log.matching(CORRECTION)]
    first_landing = {}
    for _, kind, sim_id, tick, _ in events:
        if kind == "landing":
            first_landing.setdefault(sim_id, tick)
    rows = {}
    for sim_id, reg in registered.items():
        end = None
        landed_at = None
        for position, (index, kind, landed_id, tick, site) in enumerate(events):
            if kind == "landing" and landed_id == sim_id and index > reg["line"] and site != "Discarded":
                landed_at = tick
                end = next((later[3] for later in events[position + 1:] if later[1] == "finish"), None)
                break
        disagreed = sum(1 for cid, tick, correct in corrections
                        if cid == sim_id and correct == 0 and reg["tick"] <= tick < reg["tick"] + DISAGREE_WINDOW_TICKS)
        rows[sim_id] = {"tick": reg["tick"], "authorityTick": reg["authorityTick"], "age": reg["age"],
                        "budget": reg["budget"], "landing": landed_at, "T_end": end,
                        "lineage": None if end is None else end - reg["tick"],
                        "T_end_minus_T_h": None if end is None else end - reg["authorityTick"],
                        "disagreed_after_registered": disagreed}
    for sim_id, tick in first_landing.items():
        row = rows.setdefault(sim_id, {})
        row["first_landing"] = tick
        row["disagreed_after_first_landing"] = sum(
            1 for cid, ctick, correct in corrections
            if cid == sim_id and correct == 0 and tick <= ctick < tick + DISAGREE_WINDOW_TICKS)
    for sim_id, start in starts.items():
        rows.setdefault(sim_id, {}).update({"start": start})
    return rows


def stalls_of(log):
    stalls = []
    started = False
    previous = None
    for index, line in enumerate(log.lines):
        if started and line.unix - previous >= STALL_SECONDS:
            stalls.append((index, int(round((line.unix - previous) * 1000.0))))
        previous = line.unix
        started = started or SESSION_STARTED in line.text
    return stalls


def horizon_windows(log, stalls):
    windows = []
    opened = -1
    for index, line in enumerate(log.lines):
        match = terrain_check.HORIZON.search(line.text)
        if match:
            tick = WINDOW_TICK.search(line.text[match.end():])
            windows.append((match, None if tick is None else int(tick.group(1)),
                            [ms for end, ms in stalls if opened < end <= index]))
            opened = index
    return windows


def outcome_of(text):
    if "[Machine.transition]" not in text:
        return None
    for kind, pattern in (("hit", HIT), ("block", BLOCKED)):
        match = pattern.search(text)
        if match:
            return kind, int(match.group(1)), int(match.group(2))
    return None


def authority_outcomes(log):
    return {found for found in (outcome_of(line.text) for line in log.lines) if found is not None}


def final_outcomes(log):
    by_tick = {}
    stepped = []
    for line in log.lines:
        text = line.text
        tick = None
        if "[PredictionSimulation]" in text:
            match = STEP.search(text)
            if match and match.group(2) != "Stall":
                tick = int(match.group(1))
        elif "[Resim.Pre]" in text:
            match = RESIM_STEP.search(text)
            tick = int(match.group(1)) if match else None
        if tick is not None:
            by_tick[tick] = set()
            stepped.append(tick)
            continue
        found = outcome_of(text)
        if found is not None:
            by_tick.setdefault(found[2], set()).add(found)
    final = set().union(*by_tick.values()) if by_tick else set()
    return final, (min(stepped), max(stepped)) if stepped else None


def outcome_text(outcomes):
    return ["%s id=%d tick=%d" % found for found in sorted(outcomes, key=lambda found: (found[2], found[1], found[0]))]


class DuelChecker:
    def __init__(self, run_dir):
        self.run_dir = Path(run_dir)
        self.results = []
        self.notes = {}
        self.stall_cache = {}
        run_json = self.run_dir / "run.json"
        self.run = json.loads(run_json.read_text(encoding="utf-8")) if run_json.is_file() else {}
        self.logs = {role: check.Log(self.run_dir / ("%s.log" % role)) for role in duel.ROLES}
        self.outs = {}
        for role in duel.ROLES:
            out = self.run_dir / ("%s.out.txt" % role)
            self.outs[role] = out.read_text(encoding="utf-8", errors="replace") if out.is_file() else ""

    def check(self, name, passed, detail):
        self.results.append((name, bool(passed), detail))

    def own_of(self, role):
        found = self.logs[role].matching(terrain_check.OWN)
        return int(found[0][1].group(1)) if found else 0

    def windowed(self, role):
        command = self.run.get("roles", {}).get(role, {}).get("command")
        return command is not None and "--headless" not in command

    def stalls(self, role):
        if role not in self.stall_cache:
            self.stall_cache[role] = stalls_of(self.logs[role])
        return self.stall_cache[role]

    def horizon_check(self, role):
        windows = horizon_windows(self.logs[role], self.stalls(role))
        over = [(match, tick, held) for match, tick, held in windows
                if int(match.group(1)) > int(match.group(3)) or int(match.group(2)) > int(match.group(4))]
        if not self.windowed(role):
            self.check("horizon:%s" % role, windows and not over, "%d windows; above the configured: %s" % (
                len(windows), [match.group(0) for match, _, _ in over][:3]))
            return
        stall_windows = ["%d ms in the window to tick %s (lead %s)" % (ms, tick, match.group(1))
                         for match, tick, held in windows for ms in held]
        outside = ["%s tick=%s" % (match.group(0), tick) for match, tick, held in over if not held]
        self.check("horizon:%s" % role, windows and not outside,
                   "%d windows; windowed: %d stalls of %d ms or more after the session start, their windows not gated: "
                   "%s; above the configured in a stall window %d, outside one: %s" % (
                       len(windows), len(stall_windows), int(STALL_SECONDS * 1000), stall_windows,
                       sum(1 for _, _, held in over if held), outside[:3]))
        self.notes.setdefault("stall_windows", {})[role] = stall_windows

    def agreement_checks(self):
        stalled = {role: len(self.stalls(role)) for role in duel.CLIENTS}
        gated = not any(stalled.values())
        authority = authority_outcomes(self.logs["server"])
        self.notes["agreement"] = {"gated": gated, "stalls": stalled, "authority": outcome_text(authority)}
        for role in duel.CLIENTS:
            final, span = final_outcomes(self.logs[role])
            expected = {found for found in authority if span is not None and span[0] <= found[2] <= span[1]}
            missing, extra = outcome_text(expected - final), outcome_text(final - authority)
            ok = not gated or (span is not None and not missing and not extra)
            self.check("agreement:%s" % role, ok,
                       "%s; the authority's hits and blocks against this client's final transitions over its stepped "
                       "ticks %s: authority only %s, client only %s" % (
                           "gated (no client stalled)" if gated else
                           "reported, not gated (stalls of %d ms or more per client %s)" % (
                               int(STALL_SECONDS * 1000), stalled), span, missing, extra))
            self.notes["agreement"][role] = {"span": span, "authority_only": missing, "client_only": extra}

    def world_checks(self):
        expected_k = self.run.get("grid_k", duel.GRID_K)
        expected_k = DEFAULT_GRID_K if expected_k is None else expected_k
        worlds = {}
        for role in duel.ROLES:
            found = self.logs[role].matching(WORLD_LINE)
            worlds[role] = tuple(int(found[0][1].group(i)) for i in (1, 2, 3)) if found else None
        reserved = {world[2] for world in worlds.values() if world is not None}
        ok = all(world is not None and world[0] == expected_k and world[1] == expected_k * expected_k + world[2]
                 for world in worlds.values()) and len(reserved) == 1
        self.check("world-lines", ok, "(K, slots, reserved) per peer %s; expected K=%d and slots = K^2 + reserved, one "
                   "reserved= on every peer" % (worlds, expected_k))

    def hit_checks(self, own):
        duelists = [own[role] for role in duel.DUELISTS]
        for role in ("server",) + duel.DUELISTS:
            hits = {}
            for _, match in self.logs[role].matching(HIT):
                hits.setdefault(int(match.group(1)), set()).add(int(match.group(2)))
            blocked = {}
            for _, match in self.logs[role].matching(BLOCKED):
                blocked.setdefault(int(match.group(1)), set()).add(int(match.group(2)))
            attacks = {}
            for _, match in self.logs[role].matching(ATTACK):
                attacks.setdefault(int(match.group(1)), set()).add(int(match.group(2)))
            ok = all(sim_id != 0 and hits.get(sim_id) for sim_id in duelists)
            self.check("hits:%s" % role, ok, "HitFlinch ticks per duelist %s (each duelist hit at least once); "
                       "GuardFlinch ticks %s; attack starts %s" % (
                           {sim_id: sorted(hits.get(sim_id, ()))[:6] for sim_id in duelists},
                           {k: sorted(v)[:6] for k, v in blocked.items()},
                           {k: len(v) for k, v in attacks.items()}))
            self.notes.setdefault("hits", {})[role] = {
                "hit": {str(k): sorted(v) for k, v in hits.items()},
                "guard_blocked": {str(k): sorted(v) for k, v in blocked.items()},
                "attack_starts": {str(k): sorted(v) for k, v in attacks.items()}}
        self.notes["ringout_deaths"] = {role: sum(1 for _ in self.logs[role].matching(RINGOUT)) for role in duel.ROLES}

    def projectile_check(self, own):
        thrower = own[duel.LATE_CLIENT]
        server = self.logs["server"]
        spawns = [int(m.group(2)) for _, m in server.matching(PROJECTILE_SPAWN) if int(m.group(1)) == thrower]
        ends = [(m.group(1), int(m.group(3))) for _, m in server.matching(PROJECTILE_END) if int(m.group(2)) == thrower]
        dropped = [int(m.group(2)) for _, m in server.matching(POOL_FULL) if int(m.group(1)) == thrower]
        pads = [line.text for line in self.logs[duel.LATE_CLIENT].lines if "[Standin.Pad]" in line.text]
        ok = thrower != 0 and len(spawns) == PROJECTILE_SPAWNS and len(ends) == len(spawns)
        self.check("projectile-spawns", ok, "the server's projectile spawns for %s (sim id %d) at ticks %s, count %d "
                   "(expected %d); their ends %s; pool-full drops %s; %s's pads %s" % (
                       duel.LATE_CLIENT, thrower, spawns, len(spawns), PROJECTILE_SPAWNS, ends, dropped,
                       duel.LATE_CLIENT, pads))
        self.notes["projectile"] = {"sim_id": thrower, "spawn_ticks": spawns, "ends": ends, "pool_full": dropped}

    def terrain_checks(self, own):
        guards = {}
        for role in duel.ROLES:
            found = self.logs[role].matching(terrain_check.GUARD)
            guards[role] = found[0][1] if found else None
        formula = {role: terrain_check.guard_metres(m) for role, m in guards.items() if m is not None}
        logged = {role: float(m.group(12)) for role, m in guards.items() if m is not None}
        guard_ok = len(formula) == len(duel.ROLES) and all(
            abs(formula[role] - logged[role]) <= terrain_check.GUARD_TOLERANCE for role in formula) \
            and len({m.group(0) for m in guards.values() if m is not None}) == 1
        self.check("guard", guard_ok, "G logged %s; one line on every peer" % logged)
        guard = min(formula.values()) if formula else None
        self.guard = guard

        for role in duel.CLIENTS:
            self.horizon_check(role)

        hashes, slots, streamed, rule_r = {}, {}, {}, []
        for role in duel.ROLES:
            adds = {}
            streamed[role] = 0
            for _, match in self.logs[role].matching(terrain_check.CHUNK):
                if match.group(1) != "add":
                    continue
                coord = (int(match.group(2)), int(match.group(3)))
                adds.setdefault(coord, set()).add(match.group(5))
                slots.setdefault(coord, set()).add(int(match.group(4)))
                nearest = float(match.group(7))
                if int(match.group(6)) > 0:
                    streamed[role] += 1
                if guard is not None and 0.0 <= nearest <= guard:
                    rule_r.append((role, coord, nearest))
            hashes[role] = adds
        for role in duel.CLIENTS:
            common = set(hashes["server"]) & set(hashes[role])
            differing = sorted(c for c in common if len(hashes["server"][c] | hashes[role][c]) != 1)
            self.check("chunk-hashes:%s" % role, common and not differing,
                       "%d coordinates loaded on the server and %s, %d with differing hashes %s" % (
                           len(common), role, len(differing), differing[:8]))
        several = sorted((c, sorted(found)) for c, found in slots.items() if len(found) != 1)
        reserved = {}
        for role in duel.ROLES:
            found = self.logs[role].matching(terrain_check.RESERVED)
            reserved[role] = int(found[0][1].group(1)) if found else None
        self.check("chunk-slots", not several and len(set(reserved.values())) == 1,
                   "%d coordinates added on the peers, %d with more than one slot %s; reserved= per peer %s" % (
                       len(slots), len(several), several[:8], reserved))
        self.check("streamed", all(count > 0 for count in streamed.values()),
                   "chunks added after the start set: %s" % streamed)
        self.check("rule-r-inserts", guard is not None and not rule_r,
                   "inserts with a body within G = %s m: %s" % (None if guard is None else round(guard, 3), rule_r[:8]))
        for tag, name in (("[Terrain.Late]", "late"), ("[Terrain.SlotCollision]", "slot-collisions")):
            lines = {role: [line.text for line in self.logs[role].lines if tag in line.text] for role in duel.ROLES}
            self.check(name, all(not found for found in lines.values()), "%s lines %s; first %s" % (
                tag, {role: len(found) for role, found in lines.items()},
                {role: found[0] for role, found in lines.items() if found}))

        server_samples = terrain_check.samples_of(self.logs["server"])
        for role in duel.CLIENTS:
            server_trace = [s for s in server_samples if s.sim_id == own[role]]
            client_trace = [s for s in terrain_check.samples_of(self.logs[role]) if s.sim_id == own[role]]
            spawn = (server_trace[0].x, server_trace[0].z) if server_trace else None
            settled = terrain_check.settled_from(client_trace, spawn) if spawn is not None else None
            self.check("client-settles:%s" % role, settled is not None and settled <= terrain_check.SETTLE_LIMIT_TICKS,
                       "own brawler within 1 m of its spawn %s after %s trace samples" % (spawn, settled))
            checked = {"server/%s" % role: server_trace,
                       role: client_trace[settled:] if settled is not None else []}
            for name, trace in checked.items():
                missing = sum(1 for s in trace if s.ground is None)
                centre = [s for s in trace if s.ground is not None and s.y < s.ground - terrain_check.ROOT_TOLERANCE]
                bottom = [s for s in trace if s.ground is not None and s.y - terrain_walk.CAPSULE_HALF_HEIGHT
                          < s.ground - terrain_check.ROOT_TOLERANCE]
                self.check("no-fall-through:%s" % name, trace and not missing and not centre and not bottom,
                           "%d samples; root below the surface: %d; capsule bottom below it: %d; off the terrain %d" % (
                               len(trace), len(centre), len(bottom), missing))
                start = terrain_check.landing_index(trace)
                grounded = trace[start + terrain_check.GROUNDED_AFTER_LANDING_TICKS:] if start is not None else []
                errors = [abs(s.above() - s.rest_offset()) for s in grounded
                          if s.above() is not None and s.rest_offset() is not None]
                worst = max(errors, default=None)
                self.check("grounded-height:%s" % name, errors and worst <= terrain_check.GROUNDED_TOLERANCE,
                           "%d grounded samples, largest |height - rest height| %s m" % (
                               len(errors), None if worst is None else round(worst, 4)))
            landed = terrain_check.landing_index(server_trace)
            drop = max((s.above() - s.rest_offset() for s in server_trace[:landed or 0]
                        if s.above() is not None and s.rest_offset() is not None), default=0.0)
            land_tick = server_trace[landed].tick - server_trace[0].tick if landed is not None else None
            self.check("drop:%s" % role, landed is not None and drop >= terrain_check.DROP_MIN_METRES
                       and land_tick <= terrain_check.DROP_LAND_LIMIT_TICKS,
                       "starts %.3f m above its rest height and lands %s ticks later" % (drop, land_tick))

        world = self.logs["server"].matching(terrain_check.WORLD)
        chunk_metres = int(world[0][1].group(2)) * float(world[0][1].group(3)) if world else 64.0
        origin = (float(world[0][1].group(4)), float(world[0][1].group(5))) if world else (0.0, 0.0)
        for role in duel.DUELISTS:
            trace = [s for s in server_samples if s.sim_id == own[role]]
            edges, corners = terrain_check.crossings(trace, origin, chunk_metres)
            self.check("crossings:%s" % role, edges >= MIN_WALK_EDGES,
                       "chunk edges crossed %d (at least %d; the walk is straight, corners %d not required)" % (
                           edges, MIN_WALK_EDGES, corners))
        self.chunk_metres = chunk_metres

    def anchor(self):
        return self.run.get("anchor", list(duel.ANCHOR))

    def spawn_points(self):
        anchor = self.anchor()
        targets = [(float(m.group(2)) + anchor[0], float(m.group(4)) + anchor[2])
                   for _, m in self.logs["server"].matching(TARGET)]
        return targets or duel.spawn_points(anchor)

    def late_join_check(self, own):
        joined = next((line.unix for line, m in self.logs["server"].matching(SPAWNED)
                       if int(m.group(1)) == own[duel.LATE_CLIENT] and own[duel.LATE_CLIENT] != 0), None)
        points = self.spawn_points()
        distances = {}
        samples = terrain_check.samples_of(self.logs["server"])
        traces = [line for line, _ in self.logs["server"].matching(terrain_check.TRACE)]
        for role in duel.DUELISTS:
            before = [(line.unix, s) for line, s in zip(traces, samples) if s.sim_id == own[role]
                      and joined is not None and line.unix <= joined]
            if before:
                last = before[-1][1]
                gaps = [math.hypot(last.x - px, last.z - pz) for px, pz in points]
                distances[role] = (round(last.x, 3), round(last.z, 3), round(min(gaps), 3))
            else:
                distances[role] = None
        ok = len(points) == duel.SPAWN_SLOTS and all(
            value is not None and duel.MIN_SPAWN_DISTANCE <= value[2] <= duel.MAX_SPAWN_DISTANCE
            for value in distances.values())
        self.check("late-join-distance", ok, "at %s's spawn on the server, the duelists (x, z, nearest spawn point) %s; "
                   "%d spawn points; at least %g m from every one and at most %g m from the nearest" % (
                       duel.LATE_CLIENT, distances, len(points), duel.MIN_SPAWN_DISTANCE, duel.MAX_SPAWN_DISTANCE))
        self.notes["late_join"] = {"server_unix": joined, "duelists": distances}

    def start_checks(self):
        self.notes["starts"] = {}
        self.notes["starts_frame"] = "sim: x and z as [Terrain.Start] logs them, metres from the anchor"
        anchor = self.anchor()
        for role in duel.CLIENTS:
            log = self.logs[role]
            rows = start_report(log)
            self.notes["starts"][role] = {str(k): v for k, v in sorted(rows.items())}
            registered = {k: v for k, v in rows.items() if "tick" in v}
            bad = {k: (v["T_end_minus_T_h"], v["budget"]) for k, v in registered.items()
                   if v["T_end"] is None or v["T_end_minus_T_h"] > v["budget"]}
            self.check("condition-c:%s" % role, registered and not bad,
                       "%d registered starts; T_end - T_h above the budget or missing: %s" % (len(registered), bad))
            near = []
            starts = [(sim_id, v["start"]) for sim_id, v in rows.items() if "start" in v]
            for _, match in log.matching(LATE):
                cx, cz = int(match.group(1)), int(match.group(2))
                for sim_id, start in starts:
                    gap = chunk_distance(start["x"] + anchor[0], start["z"] + anchor[2], cx, cz, self.chunk_metres)
                    if self.guard is not None and gap <= self.guard:
                        near.append((sim_id, (cx, cz), round(gap, 3)))
            self.check("late-near-starts:%s" % role, self.guard is not None and starts and not near,
                       "%d starts; [Terrain.Late] onsets within G of a start position: %s" % (len(starts), near[:6]))
            waits = [m.group(1) for _, m in log.matching(WAITING)]
            seconds = max((float(m.group(3)) for _, m in log.matching(CLIENT_START)), default=None)
            frames = max((s["waitedFrames"] for _, s in starts), default=None)
            self.check("no-waits:%s" % role, not waits,
                       "waiting lines %d %s; largest waitedSeconds %s, largest waitedFrames %s" % (
                           len(waits), waits[:4], seconds, frames))
            self.notes.setdefault("waits", {})[role] = {"waiting_lines": len(waits), "max_waited_seconds": seconds,
                                                        "max_waited_frames": frames}

    def run_checks(self):
        roles = self.run.get("roles", {})
        codes = {role: roles.get(role, {}).get("exit_code") for role in duel.ROLES}
        self.check("exit-codes", all(code == 0 for code in codes.values()), "exit codes %s" % codes)
        failed = [role for role in duel.ROLES
                  if "OG_CHECK failed" in self.logs[role].raw or "OG_CHECK failed" in self.outs[role]]
        self.check("no-og-check-failed", not failed, "OG_CHECK failed in %s" % (failed or "no process"))
        own = {role: self.own_of(role) for role in duel.CLIENTS}
        self.notes["own"] = own
        self.world_checks()
        if self.run.get("combat", True):
            self.hit_checks(own)
            self.agreement_checks()
            self.projectile_check(own)
        self.terrain_checks(own)
        self.late_join_check(own)
        self.start_checks()
        return all(passed for _, passed, _ in self.results)


def print_starts(notes):
    print("per start (not gated beyond condition C): role simId age lineage T_end-T_h budget waitedFrames waitedSeconds "
          "disagreed(registered+120) firstLanding disagreed(firstLanding+120)")
    for role, rows in notes.get("starts", {}).items():
        for sim_id, row in rows.items():
            start = row.get("start", {})
            print("  %s %s %s %s %s %s %s %s %s %s %s" % (
                role, sim_id, row.get("age"), row.get("lineage"), row.get("T_end_minus_T_h"), row.get("budget"),
                start.get("waitedFrames"), start.get("waitedSeconds"), row.get("disagreed_after_registered"),
                row.get("first_landing"), row.get("disagreed_after_first_landing")))


def main(run_dir):
    checker = DuelChecker(run_dir)
    passed = checker.run_checks()
    for name, ok, detail in checker.results:
        print("%s %s: %s" % ("PASS" if ok else "FAIL", name, detail))
    print_starts(checker.notes)
    rows = {role: check.baseline(checker.logs[role]) for role in duel.CLIENTS}
    print("baseline (not gated; task 12, client 1: %.2f resims/min, %.0f corrections/min): role seconds windows "
          "resims_req/min resims_fin/min corrections/min disagreed/min" % (TASK12_RESIMS_PER_MINUTE,
                                                                          TASK12_CORRECTIONS_PER_MINUTE))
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
