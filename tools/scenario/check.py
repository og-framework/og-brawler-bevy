# SPDX-License-Identifier: BUSL-1.1
# docs/Scenario-rationale.md

import argparse
import json
import re
import sys
from pathlib import Path

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parent))
import scenario  # noqa: E402

LINE = re.compile(r"^(?P<unix>\d+\.\d+) (?P<elapsed>\d+\.\d+) (?P<level>\w+)\s+(?P<target>\S+) \| (?P<text>.*)$")
SPAWNED = re.compile(r"\[OgBevy\.Brawler\] spawned sim_id=(\d+) local=(\d) local_index=(\S+)")
DESPAWNED = re.compile(r"\[OgBevy\.Brawler\] despawned sim_id=(\d+)")
STOPPED = re.compile(r"\[OgBevy\.Peer\] stopped role=\w+ result=(\S+) frames=(\d+) registered=(\d+) refusals=(\d+) "
                     r"joined=(\d+) left=(\d+)")
READY = re.compile(r"\[Standin\.Ready\] role=\w+ port=(\d+) own_sim_id=(\d+)")
ROSTER_MARGIN_SECONDS = 1.0
TIMING_SLACK_SECONDS = 0.1


class Line:
    def __init__(self, unix, text):
        self.unix = unix
        self.text = text


class Log:
    def __init__(self, path):
        self.lines = []
        self.raw = ""
        if path.is_file():
            self.raw = path.read_text(encoding="utf-8", errors="replace")
            for raw in self.raw.splitlines():
                match = LINE.match(raw)
                if match:
                    self.lines.append(Line(float(match.group("unix")), match.group("text")))

    def first(self, needle):
        return next((line for line in self.lines if needle in line.text), None)

    def matching(self, pattern):
        return [(line, match) for line in self.lines for match in [pattern.search(line.text)] if match]


def tag_of(text):
    for level in ("[Warning]", "[Error]"):
        if text.startswith(level):
            text = text[len(level):]
    end = text.find("]")
    return text[:end + 1] if text.startswith("[") and end >= 0 else ""


def startup_tags(log):
    opened = next((i for i, line in enumerate(log.lines) if "[OgBevy.Peer] opened" in line.text), None)
    started = next((i for i, line in enumerate(log.lines) if "[OgBevy.Peer] session started" in line.text), None)
    if opened is None or started is None or started < opened:
        return None
    window = log.lines[opened + 1:started]
    return tuple(tag for tag in (tag_of(line.text) for line in window) if tag in scenario.STARTUP_TAGS)


def lifetimes(log):
    spans = {}
    for line, match in log.matching(SPAWNED):
        spans.setdefault(int(match.group(1)), [line.unix, None, match.group(2), match.group(3)])
    for line, match in log.matching(DESPAWNED):
        sim_id = int(match.group(1))
        if sim_id in spans and spans[sim_id][1] is None:
            spans[sim_id][1] = line.unix
    return spans


def own_sim_id(log):
    found = log.matching(READY)
    return int(found[0][1].group(2)) if found else 0


def last_spawn(log, sim_id):
    spawns = [line.unix for line, match in log.matching(SPAWNED) if int(match.group(1)) == sim_id]
    return max(spawns) if spawns else None


class Checker:
    def __init__(self, run_dir):
        self.run_dir = Path(run_dir)
        self.results = []
        run_json = self.run_dir / "run.json"
        self.run = json.loads(run_json.read_text(encoding="utf-8")) if run_json.is_file() else {}
        self.logs = {role: Log(self.run_dir / ("%s.log" % role)) for role in scenario.ROLES}
        self.outs = {}
        for role in scenario.ROLES:
            out = self.run_dir / ("%s.out.txt" % role)
            self.outs[role] = out.read_text(encoding="utf-8", errors="replace") if out.is_file() else ""

    def check(self, name, passed, detail):
        self.results.append((name, bool(passed), detail))

    def run_checks(self):
        roles = self.run.get("roles", {})
        epoch = self.run.get("epoch")

        codes = {role: roles.get(role, {}).get("exit_code") for role in scenario.ROLES}
        self.check("exit-codes", all(code == 0 for code in codes.values()), "exit codes %s" % codes)

        failed = [role for role in scenario.ROLES
                  if "OG_CHECK failed" in self.logs[role].raw or "OG_CHECK failed" in self.outs[role]]
        self.check("no-og-check-failed", not failed, "OG_CHECK failed in %s" % (failed or "no process"))

        for role in scenario.ROLES:
            tags = startup_tags(self.logs[role])
            self.check("startup-tags:%s" % role, tags == scenario.STARTUP_TAGS,
                       "tags between opened and session started: %s" % (list(tags) if tags is not None else None))

        server = lifetimes(self.logs["server"])
        for role in scenario.CLIENTS:
            log = self.logs[role]
            own = own_sim_id(log)
            spans = lifetimes(log)
            mine = spans.get(own)
            own_ok = own != 0 and mine is not None and mine[2] == "1" and mine[3] == "0"
            others_remote = all(span[2] == "0" and span[3] == "none" for sim_id, span in spans.items() if sim_id != own)
            self.check("own-local:%s" % role, own_ok and others_remote,
                       "own sim id %d, spawned %s" % (own, {k: (v[2], v[3]) for k, v in sorted(spans.items())}))

            ready = log.first("[Standin.Ready]")
            end = log.first("[Standin.Quit]") or log.first("[Standin.Exit]")
            expected = set()
            if ready is not None and end is not None:
                begin_at, end_at = ready.unix + ROSTER_MARGIN_SECONDS, end.unix - ROSTER_MARGIN_SECONDS
                for sim_id, (spawned_at, despawned_at, _, _) in server.items():
                    if spawned_at <= end_at and (despawned_at is None or despawned_at >= begin_at):
                        expected.add(sim_id)
            seen = set(spans)
            unknown = seen - set(server)
            self.check("roster:%s" % role, ready is not None and expected and expected <= seen and not unknown,
                       "server ids alive in this client's window %s, registered %s, unknown to the server %s" % (
                           sorted(expected), sorted(seen), sorted(unknown)))

        leaver = own_sim_id(self.logs["client2a"])
        rejoiner = own_sim_id(self.logs["client2b"])
        for role in ("server", "client1"):
            spans = lifetimes(self.logs[role])
            left = spans.get(leaver)
            joined_at = last_spawn(self.logs[role], rejoiner)
            ok = (epoch is not None and leaver != 0 and rejoiner != 0 and leaver != rejoiner and left is not None
                  and left[1] is not None and joined_at is not None
                  and left[1] >= epoch + scenario.seconds_of(scenario.LEAVE_TICK) - TIMING_SLACK_SECONDS
                  and joined_at >= epoch + scenario.seconds_of(scenario.REJOIN_TICK) - TIMING_SLACK_SECONDS)
            detail = "leaver %d despawned at %s, rejoiner %d spawned at %s (epoch %s)" % (
                leaver, None if left is None or left[1] is None else round(left[1] - (epoch or 0), 3), rejoiner,
                None if joined_at is None else round(joined_at - (epoch or 0), 3), epoch)
            self.check("leave-rejoin:%s" % role, ok, detail)

        stopped = self.logs["server"].matching(STOPPED)
        stop = stopped[-1][1] if stopped else None
        self.check("server-counters", stop is not None and stop.group(1) == "ok" and stop.group(4) == "0"
                   and stop.group(5) == str(len(scenario.CLIENTS)) and stop.group(6) == str(len(scenario.CLIENTS)),
                   "server stop line: %s" % (stop.group(0) if stop else None))
        return all(passed for _, passed, _ in self.results)


def sum_field(log, tag, field):
    pattern = re.compile(re.escape(tag) + r".*?\b" + field + r"=(\d+)")
    total, windows = 0, 0
    for line in log.lines:
        match = pattern.search(line.text)
        if match:
            total += int(match.group(1))
            windows += 1
    return total, windows


def baseline(log):
    started = log.first("[OgBevy.Peer] session started")
    stopped = log.first("[OgBevy.Peer] stopped")
    if started is None or stopped is None or stopped.unix <= started.unix:
        return None
    minutes = (stopped.unix - started.unix) / 60.0
    requested, gate_windows = sum_field(log, "[ResimProbe.Gate]", "requested")
    finishes, _ = sum_field(log, "[ResimProbe.Apply]", "finishes")
    corrections, _ = sum_field(log, "[DivergenceProbe.Window]", "corrections")
    disagreed, _ = sum_field(log, "[DivergenceProbe.Window]", "disagreed")
    return {"seconds": round(minutes * 60.0, 3), "gate_windows": gate_windows, "resims_requested": requested,
            "resims_finished": finishes, "corrections": corrections, "disagreed": disagreed,
            "resims_requested_per_minute": round(requested / minutes, 2),
            "resims_finished_per_minute": round(finishes / minutes, 2),
            "corrections_per_minute": round(corrections / minutes, 2),
            "disagreed_per_minute": round(disagreed / minutes, 2)}


def main():
    parser = argparse.ArgumentParser(description="Checks a scenario run's logs.")
    parser.add_argument("scenario", nargs="?", choices=("default", "coop", "terrain_walk", "duel"), default="default",
                        help="the scenario run.py ran; a run.json that names another is refused")
    parser.add_argument("run_dir")
    args = parser.parse_args()
    run_json = Path(args.run_dir) / "run.json"
    recorded = json.loads(run_json.read_text(encoding="utf-8")).get("scenario", "default") if run_json.is_file() \
        else None
    if recorded is not None and recorded != args.scenario:
        print("check.py: %s is a '%s' run; check it with 'check.py %s'" % (args.run_dir, recorded, recorded),
              file=sys.stderr)
        return 2
    if args.scenario == "coop":
        import coop_check
        return coop_check.main(args.run_dir)
    if args.scenario == "terrain_walk":
        import terrain_check
        return terrain_check.main(args.run_dir)
    if args.scenario == "duel":
        import duel_check
        return duel_check.main(args.run_dir)
    checker = Checker(args.run_dir)
    passed = checker.run_checks()
    for name, ok, detail in checker.results:
        print("%s %s: %s" % ("PASS" if ok else "FAIL", name, detail))
    rows = {role: baseline(checker.logs[role]) for role in scenario.CLIENTS}
    (checker.run_dir / "baseline.json").write_text(json.dumps(rows, indent=2) + "\n", encoding="utf-8")
    print("baseline (not gated): role seconds windows resims_req/min resims_fin/min corrections/min disagreed/min")
    for role, row in rows.items():
        if row is None:
            print("  %s: no session" % role)
        else:
            print("  %s %.1f %d %.2f %.2f %.2f %.2f" % (role, row["seconds"], row["gate_windows"],
                                                      row["resims_requested_per_minute"],
                                                      row["resims_finished_per_minute"],
                                                      row["corrections_per_minute"], row["disagreed_per_minute"]))
    print("CHECK %s (%d of %d)" % ("PASSED" if passed else "FAILED", sum(ok for _, ok, _ in checker.results),
                                   len(checker.results)))
    return 0 if passed else 1


if __name__ == "__main__":
    sys.exit(main())
