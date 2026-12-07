# SPDX-License-Identifier: BUSL-1.1
# docs/Scenario-rationale.md

import json
import shutil
import sys
import tempfile
import unittest
from pathlib import Path

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parent))
import check  # noqa: E402
import scenario  # noqa: E402

EPOCH = 1000.0
STARTUP = ["[SimHost.Mode] role=x", "[Warning][SimNet.Host] role=x", "[Warning][LatencyKnobs] redundancyFrames=3",
           "[Warning][ClockSource.Config] clockRttSource=SimClock", "[Warning][SimHost.Backend] backend=jolt",
           "[SimHost.Frame] role=x"]


def line(unix, target, text):
    return "%.6f %.6f INFO  %s | %s" % (unix, unix - 990.0, target, text)


def peer_log(role, own, start, stop, spawns, despawns, extra=()):
    lines = [line(start, "standin", "[Standin.Start] role=%s" % role),
             line(start, "bevy_og_brawler", "[OgBevy.Peer] opened role=x port=1")]
    lines += [line(start + 0.01, "og_brawler::cpp", text) for text in STARTUP]
    lines.append(line(start + 0.02, "bevy_og_brawler",
                      "[OgBevy.Peer] session started role=x port=1 own_sim_id=%d" % own))
    lines.append(line(start + 0.03, "standin",
                      "[Standin.Ready] role=x port=5%d own_sim_id=%d after=0.1s" % (len(role), own)))
    events = [(at, "[OgBevy.Brawler] spawned sim_id=%d local=%d local_index=%s" % (
        sim_id, int(own == sim_id), "0" if own == sim_id else "none")) for sim_id, at in spawns]
    events += [(at, "[OgBevy.Brawler] despawned sim_id=%d" % sim_id) for sim_id, at in despawns]
    events += list(extra)
    lines += [line(at, "bevy_og_brawler" if "OgBevy" in text else "og_brawler::cpp", text)
              for at, text in sorted(events)]
    lines.append(line(stop - 0.01, "standin", "[Standin.Quit] tick=1"))
    joined = 3 if role == "server" else 0
    lines.append(line(stop, "bevy_og_brawler", "[OgBevy.Peer] stopped role=x result=ok frames=10 registered=0 "
                                                "refusals=0 joined=%d left=%d stalls=0" % (joined, joined)))
    lines.append(line(stop + 0.01, "standin", "[Standin.End] exit=0"))
    return "\n".join(lines) + "\n"


def write_run(run_dir, server_leave=0.05, client1_rejoin=0.6, rejoiner=3):
    s = scenario.seconds_of
    logs = {
        "server": peer_log("server", 0, 990.0, EPOCH + s(720),
                           [(1, 993.0), (2, 995.0), (rejoiner, EPOCH + s(300) + 0.5)],
                           [(2, EPOCH + s(240) + server_leave), (1, EPOCH + s(600) + 0.05),
                            (rejoiner, EPOCH + s(600) + 0.06)]),
        "client1": peer_log("client1", 1, 992.5, EPOCH + s(600),
                            [(1, 993.0), (2, 995.1), (rejoiner, EPOCH + s(300) + client1_rejoin)],
                            [(2, EPOCH + s(240) + 0.06)],
                            [(EPOCH + 2.0, "[Warning][ResimProbe.Gate] checks=120 declined=118 requested=2 "
                                           "requestedPerMille=16"),
                             (EPOCH + 2.0, "[Warning][ResimProbe.Apply] prepares=2 finishes=2 abandoned=0"),
                             (EPOCH + 2.0, "[Warning][DivergenceProbe.Window] class=LocallyPredicted corrections=7 "
                                           "disagreed=1 ratePerMille=142 windowSamples=120"),
                             (EPOCH + 4.0, "[Warning][DivergenceProbe.Window] class=Remote corrections=3 disagreed=0 "
                                           "ratePerMille=0 windowSamples=120")]),
        "client2a": peer_log("client2a", 2, 994.5, EPOCH + s(240), [(1, 995.0), (2, 995.0)], []),
        "client2b": peer_log("client2b", rejoiner, EPOCH + s(300), EPOCH + s(600),
                             [(1, EPOCH + s(300) + 0.5), (rejoiner, EPOCH + s(300) + 0.5)], []),
    }
    for role, text in logs.items():
        (run_dir / ("%s.log" % role)).write_text(text, encoding="utf-8")
        (run_dir / ("%s.out.txt" % role)).write_text("", encoding="utf-8")
    run = {"epoch": EPOCH, "roles": {role: {"exit_code": 0} for role in scenario.ROLES}}
    (run_dir / "run.json").write_text(json.dumps(run), encoding="utf-8")


def edit(path, old, new):
    text = path.read_text(encoding="utf-8")
    assert text.count(old) == 1, (path, old, text.count(old))
    path.write_text(text.replace(old, new), encoding="utf-8")


def drop_lines(path, needle):
    text = path.read_text(encoding="utf-8")
    kept = [raw for raw in text.splitlines() if needle not in raw]
    assert len(kept) == len(text.splitlines()) - 1, (path, needle)
    path.write_text("\n".join(kept) + "\n", encoding="utf-8")


def add_line(path, raw):
    with open(path, "a", encoding="utf-8") as log:
        log.write(raw + "\n")


def swap_lines(path, first, second):
    rows = path.read_text(encoding="utf-8").splitlines()
    a = [i for i, raw in enumerate(rows) if first in raw]
    b = [i for i, raw in enumerate(rows) if second in raw]
    assert len(a) == 1 and len(b) == 1, (path, first, second)
    rows[a[0]], rows[b[0]] = rows[b[0]], rows[a[0]]
    path.write_text("\n".join(rows) + "\n", encoding="utf-8")


def duplicate_line(path, needle):
    rows = path.read_text(encoding="utf-8").splitlines()
    at = [i for i, raw in enumerate(rows) if needle in raw]
    assert len(at) == 1, (path, needle)
    rows.insert(at[0] + 1, rows[at[0]])
    path.write_text("\n".join(rows) + "\n", encoding="utf-8")


def set_exit_code(run_dir, role, code):
    path = run_dir / "run.json"
    run = json.loads(path.read_text(encoding="utf-8"))
    run["roles"][role]["exit_code"] = code
    path.write_text(json.dumps(run), encoding="utf-8")


POISONS = [
    ("exit code 3", ["exit-codes"], lambda d: set_exit_code(d, "client2b", 3)),
    ("OG_CHECK failed in an .out.txt", ["no-og-check-failed"],
     lambda d: (d / "client1.out.txt").write_text("OG_CHECK failed: x (a.h:1): y\n", encoding="utf-8")),
    ("OG_CHECK failed in a .log", ["no-og-check-failed"],
     lambda d: add_line(d / "client2a.log", "OG_CHECK failed: x (a.h:1): y")),
    ("a start-up tag missing", ["startup-tags:client2a"], lambda d: drop_lines(d / "client2a.log", "[LatencyKnobs]")),
    ("a start-up tag misspelt", ["startup-tags:server"],
     lambda d: edit(d / "server.log", "[SimHost.Frame] role=x", "[SimHost.Framed] role=x")),
    ("two start-up tags swapped", ["startup-tags:client1"],
     lambda d: swap_lines(d / "client1.log", "[LatencyKnobs]", "[ClockSource.Config]")),
    ("a start-up tag twice", ["startup-tags:client2b"], lambda d: duplicate_line(d / "client2b.log", "[SimHost.Mode]")),
    ("the own brawler spawned remote", ["own-local:client1"],
     lambda d: edit(d / "client1.log", "spawned sim_id=1 local=1 local_index=0",
                    "spawned sim_id=1 local=0 local_index=none")),
    ("the own brawler at local index 1", ["own-local:client1"],
     lambda d: edit(d / "client1.log", "spawned sim_id=1 local=1 local_index=0",
                    "spawned sim_id=1 local=1 local_index=1")),
    ("client 2a's own brawler without its local index", ["own-local:client2a"],
     lambda d: edit(d / "client2a.log", "spawned sim_id=2 local=1 local_index=0",
                    "spawned sim_id=2 local=1 local_index=none")),
    ("a remote brawler spawned local", ["own-local:client2b"],
     lambda d: edit(d / "client2b.log", "spawned sim_id=1 local=0", "spawned sim_id=1 local=1")),
    ("a remote spawn missing on client 2a", ["roster:client2a"],
     lambda d: drop_lines(d / "client2a.log", "spawned sim_id=1 ")),
    ("a remote spawn missing on client 2b", ["roster:client2b"],
     lambda d: drop_lines(d / "client2b.log", "spawned sim_id=1 ")),
    ("an id unknown to the server on client 1", ["roster:client1"],
     lambda d: add_line(d / "client1.log", line(EPOCH + 1.0, "bevy_og_brawler",
                                                "[OgBevy.Brawler] spawned sim_id=9 local=0 local_index=none"))),
    ("the leaver despawned before tick 240", ["leave-rejoin:server"], lambda d: write_run(d, server_leave=-1.0)),
    ("the rejoiner spawned before tick 300", ["leave-rejoin:client1"], lambda d: write_run(d, client1_rejoin=-1.0)),
    ("client 2b's own id = 2, the leaver's", ["leave-rejoin:client1", "leave-rejoin:server"],
     lambda d: write_run(d, rejoiner=2)),
    ("refusals=1", ["server-counters"], lambda d: edit(d / "server.log", "refusals=0", "refusals=1")),
    ("result=StopFailed", ["server-counters"], lambda d: edit(d / "server.log", "result=ok", "result=StopFailed")),
    ("left=2", ["server-counters"], lambda d: edit(d / "server.log", "left=3", "left=2")),
]


class CheckTest(unittest.TestCase):
    def setUp(self):
        self.dir = Path(tempfile.mkdtemp(prefix="og_scenario_check_"))
        write_run(self.dir)

    def tearDown(self):
        shutil.rmtree(self.dir, ignore_errors=True)

    def failed(self):
        checker = check.Checker(self.dir)
        checker.run_checks()
        return sorted(name for name, ok, _ in checker.results if not ok)

    def test_the_synthetic_run_passes_every_check(self):
        checker = check.Checker(self.dir)
        self.assertTrue(checker.run_checks(), [r for r in checker.results if not r[1]])
        self.assertEqual(len(checker.results), 2 + 4 + 3 * 2 + 2 + 1)

    def test_each_poison_fails_exactly_its_own_check(self):
        checker = check.Checker(self.dir)
        checker.run_checks()
        names = {name for name, _, _ in checker.results}
        self.assertEqual({name for _, expected, _ in POISONS for name in expected}, names)
        for label, expected, poison in POISONS:
            with self.subTest(label):
                shutil.rmtree(self.dir)
                self.dir.mkdir()
                write_run(self.dir)
                self.assertEqual(self.failed(), [])
                poison(self.dir)
                self.assertEqual(self.failed(), sorted(expected))

    def test_the_baseline_counts_a_known_log(self):
        row = check.baseline(check.Log(self.dir / "client1.log"))
        seconds = EPOCH + 10.0 - 992.52
        self.assertAlmostEqual(row["seconds"], seconds, places=3)
        self.assertEqual((row["gate_windows"], row["resims_requested"], row["resims_finished"]), (1, 2, 2))
        self.assertEqual((row["corrections"], row["disagreed"]), (10, 1))
        self.assertAlmostEqual(row["corrections_per_minute"], round(10 / seconds * 60.0, 2))
        self.assertAlmostEqual(row["resims_requested_per_minute"], round(2 / seconds * 60.0, 2))

    def test_a_scenario_script_is_what_the_standin_parses(self):
        self.assertEqual(scenario.script_text("server"), "# the authority sends no input; it quits after the clients\n"
                                                         "720 quit\n")
        lines = scenario.script_text("client2b").splitlines()
        self.assertEqual(lines[1:3], ["300 move -1 0", "350 idle"])
        self.assertEqual(lines[-1], "600 quit")
        self.assertEqual(scenario.script_text("client2a").splitlines()[-1], "240 quit")


if __name__ == "__main__":
    unittest.main()
