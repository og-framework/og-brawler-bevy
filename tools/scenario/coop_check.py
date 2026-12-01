# SPDX-License-Identifier: BUSL-1.1
# docs/Scenario-rationale.md

import json
import re
from pathlib import Path

import check
import coop

LOCAL_SPAWN = re.compile(r"\[OgBevy\.Brawler\] spawned sim_id=(\d+) local=1 local_index=1\b")
REQUEST = re.compile(r"\[OgBevy\.LocalPlayer\] request op=(Join|Leave) index=(\d+)")
STATE = re.compile(r"\[OgBevy\.LocalPlayer\] index=1 state=(\w+) sim_id=(\d+) refusal=(\w+)")
REFUSED = re.compile(r"\[OgbCapi\.LocalPlayer\] refused op=(\w+) index=(\d+) reason=(\w+)")
SEAT = re.compile(r"\[SimHost\.Seat\] (granted|vacated) conn=(\d+) index=(\d+) id=(\d+)")
COLLECT = re.compile(r"\[CollectInput\] id=(\d+) tick=\d+ source=RemoteQueue")
POSE = re.compile(r"\[Standin\.Pose\] tick=(\d+) sim_id=(\d+) x=(-?[\d.]+) y=(-?[\d.]+) z=(-?[\d.]+)")
LISTED = re.compile(r"\[OgBevy\.Brawler\] listed sim_id=(\d+)")
STATES = ("Requested", "Live", "Leaving", "Absent")
SLACK_TICKS = 6
REMOVE_WITHIN_TICKS = 120
INPUT_SHARE = 0.9
POSE_LAG_TICKS = 15
MOVE_ALONG_METRES = 0.5
MOVE_ACROSS_METRES = 0.25


def tick_of(unix, epoch):
    return (unix - epoch) * coop.TICKS_PER_SECOND


def collapsed(values):
    out = []
    for value in values:
        if not out or out[-1] != value:
            out.append(value)
    return out


def is_subsequence(needle, haystack):
    position = iter(haystack)
    return all(any(value == wanted for value in position) for wanted in needle)


def pose_at(samples, tick):
    later = [sample for sample in samples if sample[0] >= tick]
    return min(later, key=lambda sample: sample[0]) if later else None


class CoopChecker:
    def __init__(self, run_dir):
        self.run_dir = Path(run_dir)
        self.results = []
        run_json = self.run_dir / "run.json"
        self.run = json.loads(run_json.read_text(encoding="utf-8")) if run_json.is_file() else {}
        self.logs = {role: check.Log(self.run_dir / ("%s.log" % role)) for role in coop.ROLES}
        self.outs = {}
        for role in coop.ROLES:
            out = self.run_dir / ("%s.out.txt" % role)
            self.outs[role] = out.read_text(encoding="utf-8", errors="replace") if out.is_file() else ""

    def check(self, name, passed, detail):
        self.results.append((name, bool(passed), detail))

    def joiner_on_client1(self):
        found = sorted({int(match.group(1)) for _, match in self.logs["client1"].matching(LOCAL_SPAWN)})
        return found[0] if len(found) == 1 else None

    def seats(self):
        return [(line, match) for line, match in self.logs["server"].matching(SEAT) if match.group(3) != "0"]

    def run_checks(self):
        roles = self.run.get("roles", {})
        epoch = self.run.get("epoch")
        scenario_name = self.run.get("scenario")
        logs = self.logs

        codes = {role: roles.get(role, {}).get("exit_code") for role in coop.ROLES}
        self.check("exit-codes", scenario_name == "coop" and all(code == 0 for code in codes.values()),
                   "scenario %s, exit codes %s" % (scenario_name, codes))

        failed = [role for role in coop.ROLES if "OG_CHECK failed" in logs[role].raw or "OG_CHECK failed" in self.outs[role]]
        self.check("no-og-check-failed", not failed, "OG_CHECK failed in %s" % (failed or "no process"))

        for role in coop.ROLES:
            tags = check.startup_tags(logs[role])
            self.check("startup-tags:%s" % role, tags == check.scenario.STARTUP_TAGS,
                       "tags between opened and session started: %s" % (list(tags) if tags is not None else None))

        joiner = self.joiner_on_client1()
        server = check.lifetimes(logs["server"])
        for role in coop.CLIENTS:
            log = logs[role]
            own = check.own_sim_id(log)
            spans = check.lifetimes(log)
            mine = spans.get(own)
            own_ok = own != 0 and mine is not None and mine[2] == "1" and mine[3] == "0"
            others = {sim_id: span for sim_id, span in spans.items() if sim_id != own
                      and not (role == "client1" and sim_id == joiner)}
            others_remote = all(span[2] == "0" and span[3] == "none" for span in others.values())
            self.check("own-local:%s" % role, own_ok and others_remote,
                       "own sim id %d, joiner %s, spawned %s" % (
                           own, joiner, {k: (v[2], v[3]) for k, v in sorted(spans.items())}))

            ready = log.first("[Standin.Ready]")
            end = log.first("[Standin.Quit]") or log.first("[Standin.Exit]")
            expected = set()
            if ready is not None and end is not None:
                begin_at, end_at = ready.unix + check.ROSTER_MARGIN_SECONDS, end.unix - check.ROSTER_MARGIN_SECONDS
                for sim_id, (spawned_at, despawned_at, _, _) in server.items():
                    if spawned_at <= end_at and (despawned_at is None or despawned_at >= begin_at):
                        expected.add(sim_id)
            seen = set(spans)
            unknown = seen - set(server)
            self.check("roster:%s" % role, ready is not None and expected and expected <= seen and not unknown,
                       "server ids alive in this client's window %s, registered %s, unknown to the server %s" % (
                           sorted(expected), sorted(seen), sorted(unknown)))

        self.check_requests(epoch)
        self.check_adds(epoch, joiner)
        server_joiner = self.check_seat(epoch, joiner)
        for role in coop.ROLES:
            sim_id = server_joiner if role == "server" else joiner
            spans = check.lifetimes(logs[role])
            span = spans.get(sim_id) if sim_id is not None else None
            despawned = None if span is None or span[1] is None or epoch is None else tick_of(span[1], epoch)
            ok = despawned is not None and coop.LEAVE_TICK - SLACK_TICKS <= despawned <= coop.LEAVE_TICK + REMOVE_WITHIN_TICKS
            self.check("coop-remove:%s" % role, ok, "joiner %s despawned at tick %s (leave at %d)" % (
                sim_id, None if despawned is None else round(despawned, 1), coop.LEAVE_TICK))

        primary = check.own_sim_id(logs["client1"])
        self.check_inputs(epoch, primary, server_joiner)
        self.check_moves(primary, server_joiner)

        stopped = logs["server"].matching(check.STOPPED)
        stop = stopped[-1][1] if stopped else None
        clients = str(len(coop.CLIENTS))
        self.check("server-counters", stop is not None and stop.group(1) == "ok" and stop.group(4) == "0"
                   and stop.group(5) == clients and stop.group(6) == clients,
                   "server stop line: %s" % (stop.group(0) if stop else None))
        return all(passed for _, passed, _ in self.results)

    def check_requests(self, epoch):
        log = self.logs["client1"]
        requests = [(op, int(index), tick_of(line.unix, epoch)) for line, match in log.matching(REQUEST)
                    for op, index in [match.groups()]] if epoch is not None else []
        joins = [tick for op, index, tick in requests if op == "Join" and index == 1]
        leaves = [tick for op, index, tick in requests if op == "Leave" and index == 1]
        states = collapsed(match.group(1) for _, match in log.matching(STATE))
        refusals = [match.group(0) for _, match in log.matching(REFUSED)]
        refusals += [match.group(0) for _, match in log.matching(STATE) if match.group(3) != "none"]
        ok = (len(requests) == 2 and len(joins) == 1 and len(leaves) == 1
              and coop.JOIN_TICK - SLACK_TICKS <= joins[0] < coop.JOIN_TICK + SLACK_TICKS
              and coop.LEAVE_TICK - SLACK_TICKS <= leaves[0] < coop.LEAVE_TICK + SLACK_TICKS
              and is_subsequence(STATES, states) and states[-1] == "Absent" and not refusals)
        self.check("coop-requests:client1", ok, "requests %s, index 1 states %s, refusals %s" % (
            [(op, index, round(tick, 1)) for op, index, tick in requests], states, refusals))

    def check_adds(self, epoch, joiner):
        log = self.logs["client1"]
        spans = check.lifetimes(log)
        live = {int(match.group(2)) for _, match in log.matching(STATE) if match.group(1) == "Live"}
        span = spans.get(joiner) if joiner is not None else None
        spawned = None if span is None or epoch is None else tick_of(span[0], epoch)
        ok = (joiner is not None and live == {joiner} and spawned is not None
              and coop.JOIN_TICK - SLACK_TICKS <= spawned < coop.LEAVE_TICK)
        self.check("coop-add:client1", ok, "index 1 spawned local as %s at tick %s; Live sim ids %s" % (
            joiner, None if spawned is None else round(spawned, 1), sorted(live)))

        spans = check.lifetimes(self.logs["client2"])
        span = spans.get(joiner) if joiner is not None else None
        spawned = None if span is None or epoch is None else tick_of(span[0], epoch)
        ok = (span is not None and span[2] == "0" and span[3] == "none" and spawned is not None
              and coop.JOIN_TICK - SLACK_TICKS <= spawned < coop.LEAVE_TICK)
        self.check("coop-add:client2", ok, "client 1's joiner %s spawned here as %s at tick %s" % (
            joiner, None if span is None else "local=%s local_index=%s" % (span[2], span[3]),
            None if spawned is None else round(spawned, 1)))

    def check_seat(self, epoch, joiner):
        seats = self.seats()
        granted = [(line, match) for line, match in seats if match.group(1) == "granted"]
        vacated = [(line, match) for line, match in seats if match.group(1) == "vacated"]
        server_joiner = int(granted[0][1].group(4)) if len(granted) == 1 else None
        ok = (epoch is not None and len(granted) == 1 and len(vacated) == 1
              and granted[0][1].group(3) == "1" and vacated[0][1].group(3) == "1"
              and vacated[0][1].group(4) == granted[0][1].group(4) and server_joiner == joiner
              and coop.JOIN_TICK - SLACK_TICKS <= tick_of(granted[0][0].unix, epoch) < coop.LEAVE_TICK
              and coop.LEAVE_TICK - SLACK_TICKS <= tick_of(vacated[0][0].unix, epoch))
        self.check("coop-seat:server", ok, "seats beyond index 0: %s; client 1's joiner %s" % (
            [(match.group(0), None if epoch is None else round(tick_of(line.unix, epoch), 1)) for line, match in seats],
            joiner))
        return server_joiner

    def check_inputs(self, epoch, primary, joiner):
        first, last = coop.INPUT_WINDOW
        counts = {primary: 0}
        if joiner is not None:
            counts[joiner] = 0
        if epoch is not None:
            for line, match in self.logs["server"].matching(COLLECT):
                sim_id = int(match.group(1))
                if sim_id in counts and first <= tick_of(line.unix, epoch) <= last:
                    counts[sim_id] += 1
        least = INPUT_SHARE * (last - first)
        ok = joiner is not None and primary != 0 and primary != joiner and all(n >= least for n in counts.values())
        self.check("coop-inputs:server", ok, "remote inputs collected between ticks %d and %d by sim id %s "
                   "(each needs %d; primary %s, joiner %s)" % (first, last, counts, least, primary, joiner))

    def check_moves(self, primary, joiner):
        samples = {}
        for _, match in self.logs["server"].matching(POSE):
            tick, sim_id = int(match.group(1)), int(match.group(2))
            samples.setdefault(sim_id, []).append((tick, float(match.group(3)), float(match.group(5))))
        legs = []
        for sim_id, plan in ((primary, coop.PRIMARY_LEGS), (joiner, coop.JOINER_LEGS)):
            for start, (dx, dz) in coop.legs_in_window(plan):
                a = pose_at(samples.get(sim_id, []), start + POSE_LAG_TICKS)
                b = pose_at(samples.get(sim_id, []), start + coop.LEG_MOVE_TICKS + POSE_LAG_TICKS)
                if a is None or b is None:
                    legs.append((sim_id, start, None, None, False))
                    continue
                along = (b[1] - a[1]) * dx + (b[2] - a[2]) * dz
                across = abs((b[1] - a[1]) * dz - (b[2] - a[2]) * dx)
                legs.append((sim_id, start, round(along, 3), round(across, 3),
                             along >= MOVE_ALONG_METRES and across <= MOVE_ACROSS_METRES))
        ok = joiner is not None and primary != 0 and all(leg[4] for leg in legs)
        self.check("coop-moves:server", ok, "legs (sim id, start tick, along m, across m, ok): %s" % legs)


def listed_otherwise(log):
    return len(log.matching(LISTED))


PROBE_WINDOW_TICKS = 120
COOP_SHARE = 0.75
PHASE_FIELDS = (("[ResimProbe.Gate]", "requested", "resims_requested"),
                ("[ResimProbe.Apply]", "finishes", "resims_finished"),
                ("[DivergenceProbe.Window]", "corrections", "corrections"),
                ("[DivergenceProbe.Window]", "disagreed", "disagreed"))


def coop_share(end_tick):
    begin = end_tick - PROBE_WINDOW_TICKS
    overlap = min(end_tick, coop.LEAVE_TICK) - max(begin, coop.JOIN_TICK)
    return max(0.0, overlap) / PROBE_WINDOW_TICKS


def phase_windows(log, epoch, phase):
    """Sums each probe field over the windows of one phase: "coop" (at least COOP_SHARE of the window between the
    join and the leave) or "solo" (none of it). Each field is summed over its own line's windows."""
    row = {}
    for needle, field, key in PHASE_FIELDS:
        pattern = re.compile(re.escape(needle) + r".*?\b" + field + r"=(\d+)")
        total, ends = 0, set()
        for line in log.lines:
            match = pattern.search(line.text)
            if not match:
                continue
            end = tick_of(line.unix, epoch)
            share = coop_share(end)
            if (phase == "coop" and share >= COOP_SHARE) or (phase == "solo" and share == 0.0):
                total += int(match.group(1))
                ends.add(round(end))
        windows = len(ends)
        row[key] = total
        row[key + "_windows"] = windows
        minutes = windows * PROBE_WINDOW_TICKS / coop.TICKS_PER_SECOND / 60.0
        row[key + "_per_minute"] = round(total / minutes, 2) if minutes > 0 else None
    return row


def main(run_dir):
    checker = CoopChecker(run_dir)
    passed = checker.run_checks()
    for name, ok, detail in checker.results:
        print("%s %s: %s" % ("PASS" if ok else "FAIL", name, detail))
    rows = {role: check.baseline(checker.logs[role]) for role in coop.CLIENTS}
    epoch = checker.run.get("epoch")
    listed = {role: listed_otherwise(checker.logs[role]) for role in coop.CLIENTS}
    print("baseline (not gated): role seconds windows resims_req/min resims_fin/min corrections/min disagreed/min")
    for role, row in rows.items():
        if row is None:
            print("  %s: no session" % role)
        else:
            print("  %s %.1f %d %.2f %.2f %.2f %.2f" % (role, row["seconds"], row["gate_windows"],
                                                      row["resims_requested_per_minute"],
                                                      row["resims_finished_per_minute"],
                                                      row["corrections_per_minute"], row["disagreed_per_minute"]))
    phases = {phase: phase_windows(checker.logs["client1"], epoch, phase) for phase in ("coop", "solo")} \
        if epoch is not None else {}
    for phase, row in phases.items():
        print("  client1 %s windows: resims_req/min %s (%d windows), resims_fin/min %s, corrections/min %s (%d windows), "
              "disagreed/min %s" % (phase, row["resims_requested_per_minute"], row["resims_requested_windows"],
                                    row["resims_finished_per_minute"], row["corrections_per_minute"],
                                    row["corrections_windows"], row["disagreed_per_minute"]))
    print("listings that differed from a spawn's tags (not gated): %s" % listed)
    (checker.run_dir / "baseline.json").write_text(json.dumps({"rows": rows, "client1_phases": phases,
                                                               "listed_otherwise": listed}, indent=2) + "\n",
                                                   encoding="utf-8")
    print("CHECK %s (%d of %d)" % ("PASSED" if passed else "FAILED", sum(ok for _, ok, _ in checker.results),
                                   len(checker.results)))
    return 0 if passed else 1
