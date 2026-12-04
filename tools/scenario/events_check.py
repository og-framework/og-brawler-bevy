# SPDX-License-Identifier: BUSL-1.1
# docs/Scenario-rationale.md

import argparse
import re
import sys
from collections import Counter
from pathlib import Path

sys.dont_write_bytecode = True

TRANSITIONS = {
    "ringout_death": re.compile(r"\[Ringout\.death\] id=(\d+) tick=(\d+)"),
    "respawn": re.compile(r"\[Ringout\.respawn\] id=(\d+) tick=(\d+)"),
    "hit": re.compile(r"\[Machine\.transition\] id=(\d+) tick=(\d+) \S+ -> HitFlinch"),
}
EVENT = re.compile(r"\[OgBevy\.Event\] tick=(\d+) kind=(\S+) id=(\d+) other=(\d+) state=(\S+) was_predicted=([01]) "
                   r"observed=(\d+) ")
COMMAND = re.compile(r"\[OgbCapi\.Command\] (start_match|stop_match|spawned|despawned)\b(.*)$")
RESOLVE_TICKS = 12


def messages(path):
    if not path.is_file():
        return []
    out = []
    for line in path.read_text(encoding="utf-8", errors="replace").splitlines():
        bar = line.find(" | ")
        out.append(line[bar + 3:] if bar >= 0 else line)
    return out


def logged(lines):
    """Every (kind, tick, id) the simulation logged, with how many times."""
    found = Counter()
    for text in lines:
        for kind, pattern in TRANSITIONS.items():
            match = pattern.search(text)
            if match:
                found[(kind, int(match.group(2)), int(match.group(1)))] += 1
    return found


def events(lines):
    out = []
    for text in lines:
        match = EVENT.search(text)
        if match:
            out.append({"key": (match.group(2), int(match.group(1)), int(match.group(3))), "state": match.group(5),
                        "was_predicted": match.group(6) == "1", "observed": int(match.group(7))})
    return out


class Report:
    def __init__(self):
        self.results = []

    def add(self, name, ok, detail):
        self.results.append((name, ok, detail))

    def ok(self):
        return all(ok for _, ok, _ in self.results)

    def text(self):
        return "\n".join("%s %s: %s" % ("PASS" if ok else "FAIL", name, detail) for name, ok, detail in self.results)


def check_server(report, lines):
    truth = logged(lines)
    records = events(lines)
    confirmed = Counter(event["key"] for event in records if event["state"] == "confirmed")
    for kind in TRANSITIONS:
        keys = sorted(key for key in truth if key[0] == kind)
        dropped = [key for key in keys if confirmed[key] == 0]
        doubled = [key for key in keys if confirmed[key] > 1]
        unlogged = sorted(key for key in confirmed if key[0] == kind and key not in truth)
        report.add("server:%s" % kind, not dropped and not doubled and not unlogged,
                   "%d logged, %d confirmed events; dropped %s, doubled %s, never logged %s" % (
                       len(keys), sum(confirmed[key] for key in keys), dropped[:5], doubled[:5], unlogged[:5]))
    other = [event for event in records if event["state"] != "confirmed" or event["was_predicted"]]
    report.add("server:all_confirmed", not other, "%d events, %d not plainly confirmed %s" % (
        len(records), len(other), [event["key"] for event in other][:5]))
    return set(truth)


def check_client(report, role, lines, server_keys):
    records = events(lines)
    states = {}
    for event in records:
        states.setdefault(event["key"], Counter())[event["state"]] += 1
    repeated = sorted(key for key, seen in states.items() if any(count > 1 for count in seen.values()))
    report.add("%s:one_record_per_state" % role, not repeated, "%d keys, repeated %s" % (len(states), repeated[:5]))
    wrongly = sorted(key for key, seen in states.items() if seen["confirmed"] and key not in server_keys)
    report.add("%s:confirmed_by_server" % role, not wrongly, "%d confirmed, %d the server never logged %s" % (
        sum(1 for seen in states.values() if seen["confirmed"]), len(wrongly), wrongly[:5]))
    flagged_wrongly = sorted(key for key, seen in states.items() if seen["never_confirmed"] and key in server_keys)
    newest = max((event["observed"] for event in records), default=0)
    unconfirmed = [key for key, seen in states.items() if seen["predicted"] and key not in server_keys]
    unflagged = sorted(key for key in unconfirmed
                       if not states[key]["never_confirmed"] and key[1] + 2 * RESOLVE_TICKS < newest)
    report.add("%s:unconfirmed_flagged" % role, not unflagged,
               "%d predicted the server never logged, %d flagged never_confirmed, unflagged %s; %d flagged though the "
               "server logged them %s" % (len(unconfirmed), sum(1 for key in unconfirmed if states[key]["never_confirmed"]),
                                         unflagged[:5], len(flagged_wrongly), flagged_wrongly[:5]))
    twice = sorted(key for key, count in logged(lines).items() if count > 1)
    covered = [key for key in twice if key in states]
    repeated_relogged = [key for key in covered if any(count > 1 for count in states[key].values())]
    report.add("%s:relogged_once" % role, not repeated_relogged,
               "%d transitions logged more than once (resims), %d with events, %d with a repeated record %s" % (
                   len(twice), len(covered), len(repeated_relogged), repeated_relogged[:5]))
    return Counter(event["state"] for event in records)


def check_match(report, lines):
    sequence = []
    for text in lines:
        match = COMMAND.search(text)
        if match:
            sequence.append(match.group(1))
    expected_shape = ["start_match", "spawned", "spawned", "stop_match", "despawned", "despawned", "start_match",
                      "spawned", "spawned"]
    report.add("server:match_round_trip", sequence[:len(expected_shape)] == expected_shape,
               "commands %s" % sequence)
    stops = [text for text in lines if "[OgbCapi.Command] despawned" in text]
    report.add("server:stop_despawns", len(stops) >= 2 and all("why=stop_match" in text for text in stops[:2]),
               "%d despawns, the first two %s" % (len(stops), [text.split("why=")[-1] for text in stops[:2]]))
    refused = [text for text in lines if "[OgBevy.Command]" in text and " ok" not in text]
    report.add("server:commands_ok", not refused, "%d refused %s" % (len(refused), refused[:3]))


def check_run(run_dir, match=False):
    report = Report()
    server = messages(run_dir / "server.log")
    server_keys = check_server(report, server)
    tallies = {}
    for path in sorted(run_dir.glob("client*.log")):
        tallies[path.stem] = check_client(report, path.stem, messages(path), server_keys)
    if match:
        check_match(report, server)
    return report, tallies


def main():
    parser = argparse.ArgumentParser(description="Checks a run's gameplay events against its simulation's own lines.")
    parser.add_argument("run_dir")
    parser.add_argument("--match", action="store_true", help="also check the host_match command round trip")
    args = parser.parse_args()
    report, tallies = check_run(Path(args.run_dir), args.match)
    print(report.text())
    for role, tally in tallies.items():
        print("%s events: %s" % (role, dict(sorted(tally.items()))))
    print("events_check: %s" % ("PASS" if report.ok() else "FAIL"))
    return 0 if report.ok() else 1


if __name__ == "__main__":
    sys.exit(main())
