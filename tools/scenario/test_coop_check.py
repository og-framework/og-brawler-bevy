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
import coop  # noqa: E402
import coop_check  # noqa: E402

EPOCH = 1000.0
STARTUP = ["[SimHost.Mode] role=x", "[Warning][SimNet.Host] role=x", "[Warning][LatencyKnobs] redundancyFrames=3",
           "[Warning][ClockSource.Config] clockRttSource=SimClock", "[Warning][SimHost.Backend] backend=jolt",
           "[SimHost.Frame] role=x"]
PRIMARY, WATCHER, JOINER = 1, 2, 3
SIM_LAG_TICKS = 8


def at(tick):
    return EPOCH + coop.seconds_of(tick)


def line(unix, target, text):
    return "%.6f %.6f INFO  %s | %s" % (unix, unix - 990.0, target, text)


def target_of(text):
    if "OgBevy" in text:
        return "bevy_og_brawler"
    if "Standin" in text:
        return "standin"
    return "og_brawler::cpp"


def spawn(sim_id, local_index):
    return "[OgBevy.Brawler] spawned sim_id=%d local=%d local_index=%s" % (
        sim_id, int(local_index is not None), "none" if local_index is None else local_index)


def despawn(sim_id):
    return "[OgBevy.Brawler] despawned sim_id=%d" % sim_id


def peer_log(role, own, start, stop, events, joined=0):
    lines = [line(start, "standin", "[Standin.Start] role=%s" % role),
             line(start, "bevy_og_brawler", "[OgBevy.Peer] opened role=x port=1")]
    lines += [line(start + 0.01, "og_brawler::cpp", text) for text in STARTUP]
    lines.append(line(start + 0.02, "bevy_og_brawler",
                      "[OgBevy.Peer] session started role=x port=1 own_sim_id=%d" % own))
    lines.append(line(start + 0.03, "standin",
                      "[Standin.Ready] role=x port=5%d own_sim_id=%d after=0.1s" % (len(role), own)))
    lines += [line(unix, target_of(text), text) for unix, text in sorted(events)]
    lines.append(line(stop - 0.01, "standin", "[Standin.Quit] tick=1"))
    lines.append(line(stop, "bevy_og_brawler", "[OgBevy.Peer] stopped role=x result=ok frames=10 registered=0 "
                                                "refusals=0 joined=%d left=%d stalls=0" % (joined, joined)))
    lines.append(line(stop + 0.01, "standin", "[Standin.End] exit=0"))
    return "\n".join(lines) + "\n"


def walk(origin, legs, tick):
    x, z = origin
    for start, (dx, dz) in legs:
        moving = min(max(tick - start - SIM_LAG_TICKS, 0), coop.LEG_MOVE_TICKS)
        x += dx * moving / coop.TICKS_PER_SECOND
        z += dz * moving / coop.TICKS_PER_SECOND
    return x, z


def server_events(joiner_axis="z"):
    events = [(992.6, spawn(PRIMARY, None)), (994.6, spawn(WATCHER, None)),
              (992.55, "[SimHost.Seat] granted conn=7 index=0 id=%d" % PRIMARY),
              (994.55, "[SimHost.Seat] granted conn=8 index=0 id=%d" % WATCHER),
              (at(121), "[SimHost.Seat] granted conn=7 index=1 id=%d" % JOINER),
              (at(123), spawn(JOINER, None)),
              (at(360.5), "[SimHost.Seat] vacated conn=7 index=1 id=%d" % JOINER),
              (at(360.6), despawn(JOINER)),
              (at(600.2), "[SimHost.Seat] vacated conn=7 index=0 id=%d" % PRIMARY), (at(600.3), despawn(PRIMARY)),
              (at(600.4), "[SimHost.Seat] vacated conn=8 index=0 id=%d" % WATCHER), (at(600.5), despawn(WATCHER))]
    for tick in range(0, 600):
        for sim_id in (PRIMARY, WATCHER):
            events.append((at(tick) + 0.001, "[CollectInput] id=%d tick=%d source=RemoteQueue queuedTick=0" % (
                sim_id, tick + 100)))
        if 125 <= tick < 360:
            events.append((at(tick) + 0.002, "[CollectInput] id=%d tick=%d source=RemoteQueue queuedTick=0" % (
                JOINER, tick + 100)))
    joiner_legs = {"z": coop.JOINER_LEGS,
                   "x": tuple((s, (d[1], d[0])) for s, d in coop.JOINER_LEGS),
                   "diagonal": tuple((s, (d[1], d[1])) for s, d in coop.JOINER_LEGS)}[joiner_axis]
    for tick in range(0, 720, 5):
        x, z = walk((3.0, 0.0), coop.PRIMARY_LEGS, tick)
        events.append((at(tick) + 0.003, "[Standin.Pose] tick=%d sim_id=%d x=%.4f y=1.0600 z=%.4f" % (
            tick, PRIMARY, x, z)))
        if 125 <= tick < 360:
            x, z = walk((4.5, 0.0), joiner_legs, tick)
            events.append((at(tick) + 0.004, "[Standin.Pose] tick=%d sim_id=%d x=%.4f y=1.0600 z=%.4f" % (
                tick, JOINER, x, z)))
    return events


def client1_events():
    def state(tick, name, sim_id):
        return (at(tick), "[OgBevy.LocalPlayer] index=1 state=%s sim_id=%d refusal=none serial=0" % (name, sim_id))

    return [(993.0, spawn(PRIMARY, 0)), (995.0, spawn(WATCHER, None)),
            (992.9, "[OgBevy.LocalPlayer] index=0 state=Live sim_id=1 refusal=none serial=0"),
            (992.95, "[OgBevy.LocalPlayer] index=1 state=Absent sim_id=0 refusal=none serial=0"),
            (at(120.5), "[OgBevy.LocalPlayer] request op=Join index=1"),
            state(120.5, "Requested", 0), state(124, "Live", JOINER), (at(124.1), spawn(JOINER, 1)),
            (at(360.2), "[OgBevy.LocalPlayer] request op=Leave index=1"),
            state(360.2, "Leaving", JOINER), state(361, "Absent", 0), (at(361.1), despawn(JOINER)),
            (at(110), "[Warning][ResimProbe.Gate] checks=120 declined=118 requested=2 requestedPerMille=16"),
            (at(110), "[Warning][ResimProbe.Apply] prepares=2 finishes=2 abandoned=0"),
            (at(118), "[Warning][DivergenceProbe.Window] class=LocallyPredicted corrections=60 disagreed=2"),
            (at(118), "[Warning][DivergenceProbe.Window] class=RemoteProxy corrections=60 disagreed=0"),
            (at(230), "[Warning][ResimProbe.Gate] checks=120 declined=119 requested=1 requestedPerMille=8"),
            (at(230), "[Warning][ResimProbe.Apply] prepares=1 finishes=1 abandoned=0"),
            (at(238), "[Warning][DivergenceProbe.Window] class=LocallyPredicted corrections=80 disagreed=1"),
            (at(238), "[Warning][DivergenceProbe.Window] class=RemoteProxy corrections=40 disagreed=0"),
            (at(350), "[Warning][ResimProbe.Gate] checks=120 declined=117 requested=3 requestedPerMille=25"),
            (at(350), "[Warning][ResimProbe.Apply] prepares=3 finishes=3 abandoned=0"),
            (at(358), "[Warning][DivergenceProbe.Window] class=LocallyPredicted corrections=80 disagreed=0"),
            (at(358), "[Warning][DivergenceProbe.Window] class=RemoteProxy corrections=40 disagreed=1"),
            (at(470), "[Warning][ResimProbe.Gate] checks=120 declined=120 requested=0 requestedPerMille=0"),
            (at(470), "[Warning][ResimProbe.Apply] prepares=0 finishes=0 abandoned=0"),
            (at(478), "[Warning][DivergenceProbe.Window] class=LocallyPredicted corrections=60 disagreed=0"),
            (at(478), "[Warning][DivergenceProbe.Window] class=RemoteProxy corrections=60 disagreed=0")]


def client2_events(joiner_spawn_tick=125):
    return [(993.1, spawn(PRIMARY, None)), (995.0, spawn(WATCHER, 0)), (at(joiner_spawn_tick), spawn(JOINER, None)),
            (at(361.5), despawn(JOINER))]


def write_run(run_dir, joiner_axis="z", client2_joiner_spawn=125):
    logs = {
        "server": peer_log("server", 0, 990.0, at(720), server_events(joiner_axis), joined=2),
        "client1": peer_log("client1", PRIMARY, 992.5, at(600), client1_events()),
        "client2": peer_log("client2", WATCHER, 994.5, at(600), client2_events(client2_joiner_spawn)),
    }
    for role, text in logs.items():
        (run_dir / ("%s.log" % role)).write_text(text, encoding="utf-8")
        (run_dir / ("%s.out.txt" % role)).write_text("", encoding="utf-8")
    run = {"scenario": "coop", "epoch": EPOCH, "roles": {role: {"exit_code": 0} for role in coop.ROLES}}
    (run_dir / "run.json").write_text(json.dumps(run), encoding="utf-8")


def edit(path, old, new):
    text = path.read_text(encoding="utf-8")
    assert text.count(old) == 1, (path, old, text.count(old))
    path.write_text(text.replace(old, new), encoding="utf-8")


def drop_lines(path, needle, expected=1):
    text = path.read_text(encoding="utf-8")
    kept = [raw for raw in text.splitlines() if needle not in raw]
    assert len(kept) == len(text.splitlines()) - expected, (path, needle, len(text.splitlines()) - len(kept))
    path.write_text("\n".join(kept) + "\n", encoding="utf-8")


def drop_every_other(path, needle):
    rows = path.read_text(encoding="utf-8").splitlines()
    hits = [i for i, raw in enumerate(rows) if needle in raw]
    assert hits, (path, needle)
    dropped = set(hits[::2])
    path.write_text("\n".join(raw for i, raw in enumerate(rows) if i not in dropped) + "\n", encoding="utf-8")


def drop_in_window(path, needle, first, last):
    rows = path.read_text(encoding="utf-8").splitlines()
    kept, dropped = [], 0
    for raw in rows:
        if needle in raw and at(first) <= float(raw.split()[0]) <= at(last):
            dropped += 1
            continue
        kept.append(raw)
    assert dropped and any(needle in raw for raw in kept), (path, needle, dropped)
    path.write_text("\n".join(kept) + "\n", encoding="utf-8")


def replace_on_lines(path, needle, old, new):
    rows = path.read_text(encoding="utf-8").splitlines()
    hits = [i for i, raw in enumerate(rows) if needle in raw and old in raw]
    assert hits, (path, needle, old)
    for i in hits:
        rows[i] = rows[i].replace(old, new)
    path.write_text("\n".join(rows) + "\n", encoding="utf-8")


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
    hit = [i for i, raw in enumerate(rows) if needle in raw]
    assert len(hit) == 1, (path, needle)
    rows.insert(hit[0] + 1, rows[hit[0]])
    path.write_text("\n".join(rows) + "\n", encoding="utf-8")


def set_run(run_dir, change):
    path = run_dir / "run.json"
    run = json.loads(path.read_text(encoding="utf-8"))
    change(run)
    path.write_text(json.dumps(run), encoding="utf-8")


def retime(path, needle, tick):
    rows = path.read_text(encoding="utf-8").splitlines()
    hit = [i for i, raw in enumerate(rows) if needle in raw]
    assert len(hit) == 1, (path, needle)
    text = rows[hit[0]].split(" | ", 1)[1]
    rows[hit[0]] = line(at(tick), target_of(text), text)
    path.write_text("\n".join(rows) + "\n", encoding="utf-8")


S, C1, C2 = "server.log", "client1.log", "client2.log"

POISONS = [
    ("exit code 3", ["exit-codes"], lambda d: set_run(d, lambda r: r["roles"]["client2"].update(exit_code=3))),
    ("a default run's run.json", ["exit-codes"], lambda d: set_run(d, lambda r: r.update(scenario="default"))),
    ("OG_CHECK failed in an .out.txt", ["no-og-check-failed"],
     lambda d: (d / "client1.out.txt").write_text("OG_CHECK failed: x (a.h:1): y\n", encoding="utf-8")),
    ("OG_CHECK failed in a .log", ["no-og-check-failed"], lambda d: add_line(d / S, "OG_CHECK failed: x (a.h:1): y")),
    ("a start-up tag missing", ["startup-tags:server"], lambda d: drop_lines(d / S, "[LatencyKnobs]")),
    ("two start-up tags swapped", ["startup-tags:client1"],
     lambda d: swap_lines(d / C1, "[LatencyKnobs]", "[ClockSource.Config]")),
    ("a start-up tag twice", ["startup-tags:client2"], lambda d: duplicate_line(d / C2, "[SimHost.Mode]")),
    ("client 2's own brawler spawned remote", ["own-local:client2"],
     lambda d: edit(d / C2, spawn(WATCHER, 0), spawn(WATCHER, None))),
    ("client 1's primary at local index 1: two index-1 brawlers, so no joiner",
     ["own-local:client1", "coop-add:client1", "coop-add:client2", "coop-seat:server", "coop-remove:client1",
      "coop-remove:client2"],
     lambda d: edit(d / C1, spawn(PRIMARY, 0), spawn(PRIMARY, 1))),
    ("a remote brawler spawned local on client 1", ["own-local:client1"],
     lambda d: edit(d / C1, spawn(WATCHER, None), "[OgBevy.Brawler] spawned sim_id=2 local=1 local_index=none")),
    ("an id unknown to the server on client 1", ["roster:client1"],
     lambda d: add_line(d / C1, line(at(200), "bevy_og_brawler", spawn(9, None)))),
    ("a remote spawn missing on client 2", ["roster:client2"], lambda d: drop_lines(d / C2, spawn(PRIMARY, None))),
    ("no leave request", ["coop-requests:client1"],
     lambda d: drop_lines(d / C1, "[OgBevy.LocalPlayer] request op=Leave index=1")),
    ("the join requested at tick 200", ["coop-requests:client1"],
     lambda d: retime(d / C1, "[OgBevy.LocalPlayer] request op=Join index=1", 200)),
    ("the leave requested at tick 300", ["coop-requests:client1"],
     lambda d: retime(d / C1, "[OgBevy.LocalPlayer] request op=Leave index=1", 300)),
    ("index 1 never Leaving", ["coop-requests:client1"], lambda d: drop_lines(d / C1, "index=1 state=Leaving")),
    ("index 1 Requested again after its last Absent", ["coop-requests:client1"],
     lambda d: add_line(d / C1, line(at(400), "bevy_og_brawler",
                                     "[OgBevy.LocalPlayer] index=1 state=Requested sim_id=0 refusal=none serial=0"))),
    ("a second join request, for index 2", ["coop-requests:client1"],
     lambda d: add_line(d / C1, line(at(200), "bevy_og_brawler", "[OgBevy.LocalPlayer] request op=Join index=2"))),
    ("a refusal on client 1", ["coop-requests:client1"],
     lambda d: add_line(d / C1, line(at(122), "og_brawler::cpp",
                                     "[OgbCapi.LocalPlayer] refused op=Join index=1 reason=IndexOutOfRange"))),
    ("the joiner spawned before the join", ["coop-add:client1"], lambda d: retime(d / C1, spawn(JOINER, 1), 100)),
    ("index 1 Live with another sim id", ["coop-add:client1"],
     lambda d: edit(d / C1, "index=1 state=Live sim_id=3", "index=1 state=Live sim_id=4")),
    ("client 2 sees the joiner only after the leave", ["coop-add:client2"], lambda d: write_run(d, client2_joiner_spawn=400)),
    ("client 2 registers the joiner local", ["coop-add:client2", "own-local:client2"],
     lambda d: edit(d / C2, spawn(JOINER, None), spawn(JOINER, 1))),
    ("client 2 registers the joiner local=1 with no index", ["coop-add:client2", "own-local:client2"],
     lambda d: edit(d / C2, spawn(JOINER, None), "[OgBevy.Brawler] spawned sim_id=3 local=1 local_index=none")),
    ("client 2 registers the joiner local=0 with index 1", ["coop-add:client2", "own-local:client2"],
     lambda d: edit(d / C2, spawn(JOINER, None), "[OgBevy.Brawler] spawned sim_id=3 local=0 local_index=1")),
    ("no vacated seat", ["coop-seat:server"], lambda d: drop_lines(d / S, "vacated conn=7 index=1")),
    ("the vacate names id 4 while the grant names 3", ["coop-seat:server"],
     lambda d: edit(d / S, "vacated conn=7 index=1 id=3", "vacated conn=7 index=1 id=4")),
    ("the seat granted at index 2", ["coop-seat:server"],
     lambda d: (edit(d / S, "granted conn=7 index=1", "granted conn=7 index=2"),
                edit(d / S, "vacated conn=7 index=1", "vacated conn=7 index=2"))),
    ("the seat granted before the join", ["coop-seat:server"],
     lambda d: retime(d / S, "granted conn=7 index=1", 60)),
    ("the server seats another id than client 1's joiner",
     ["coop-seat:server", "coop-remove:server", "coop-inputs:server", "coop-moves:server"],
     lambda d: (edit(d / S, "granted conn=7 index=1 id=3", "granted conn=7 index=1 id=4"),
                edit(d / S, "vacated conn=7 index=1 id=3", "vacated conn=7 index=1 id=4"))),
    ("the server despawns the joiner at tick 500", ["coop-remove:server"], lambda d: retime(d / S, despawn(JOINER), 500)),
    ("client 1 never despawns the joiner", ["coop-remove:client1"], lambda d: drop_lines(d / C1, despawn(JOINER))),
    ("client 2 despawns the joiner before the leave", ["coop-remove:client2"],
     lambda d: retime(d / C2, despawn(JOINER), 340)),
    ("half the joiner's inputs missing", ["coop-inputs:server"],
     lambda d: drop_every_other(d / S, "[CollectInput] id=3 ")),
    ("the primary's inputs not from its queue", ["coop-inputs:server"],
     lambda d: replace_on_lines(d / S, "[CollectInput] id=1 ", "source=RemoteQueue", "source=Hold")),
    ("the primary's inputs missing between ticks 130 and 350 only", ["coop-inputs:server"],
     lambda d: drop_in_window(d / S, "[CollectInput] id=1 ", *coop.INPUT_WINDOW)),
    ("the joiner walks along x", ["coop-moves:server"], lambda d: write_run(d, joiner_axis="x")),
    ("the joiner walks diagonally: along its axis, and as far across", ["coop-moves:server"],
     lambda d: write_run(d, joiner_axis="diagonal")),
    ("the primary's poses missing", ["coop-moves:server"], lambda d: drop_lines(d / S, "sim_id=1 x=", 144)),
    ("refusals=1", ["server-counters"], lambda d: edit(d / S, "refusals=0", "refusals=1")),
    ("left=1", ["server-counters"], lambda d: edit(d / S, "left=2", "left=1")),
    ("result=StopFailed", ["server-counters"], lambda d: edit(d / S, "result=ok", "result=StopFailed")),
]


class CoopCheckTest(unittest.TestCase):
    def setUp(self):
        self.dir = Path(tempfile.mkdtemp(prefix="og_scenario_coop_check_"))
        write_run(self.dir)

    def tearDown(self):
        shutil.rmtree(self.dir, ignore_errors=True)

    def failed(self):
        checker = coop_check.CoopChecker(self.dir)
        checker.run_checks()
        return sorted(name for name, ok, _ in checker.results if not ok)

    def test_the_synthetic_run_passes_every_check(self):
        checker = coop_check.CoopChecker(self.dir)
        self.assertTrue(checker.run_checks(), [r for r in checker.results if not r[1]])
        self.assertEqual(len(checker.results), 2 + 3 + 2 * 2 + 1 + 2 + 1 + 3 + 1 + 1 + 1)

    def test_each_poison_fails_exactly_its_own_checks(self):
        checker = coop_check.CoopChecker(self.dir)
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

    def test_the_phase_figures_count_a_known_log(self):
        log = coop_check.check.Log(self.dir / "client1.log")
        coop_row = coop_check.phase_windows(log, EPOCH, "coop")
        solo_row = coop_check.phase_windows(log, EPOCH, "solo")
        self.assertEqual((coop_row["resims_requested"], coop_row["resims_requested_windows"]), (4, 2))
        self.assertEqual((coop_row["corrections"], coop_row["corrections_windows"]), (240, 2))
        self.assertEqual(coop_row["corrections_per_minute"], 3600.0)
        self.assertEqual(coop_row["disagreed_per_minute"], 30.0)
        self.assertEqual((solo_row["resims_requested"], solo_row["resims_requested_windows"]), (2, 1))
        self.assertEqual((solo_row["corrections"], solo_row["corrections_windows"]), (120, 1))
        self.assertEqual(coop_check.coop_share(240), 1.0)
        self.assertEqual(coop_check.coop_share(150), 0.25)
        self.assertEqual(coop_check.coop_share(480), 0.0)

    def test_the_coop_scripts_are_the_timeline(self):
        lines = coop.script_text("client1").splitlines()
        self.assertIn("120 join_local", lines)
        self.assertIn("360 leave_local", lines)
        self.assertIn("140 local 1 move 0 1", lines)
        self.assertIn("0 move -1 0", lines)
        self.assertEqual(lines[-1], "600 quit")
        self.assertEqual(coop.script_text("client2").splitlines()[1:], ["0 idle", "600 quit"])
        self.assertEqual(coop.script_text("server").splitlines()[-1], "720 quit")
        self.assertEqual([start for start, _ in coop.legs_in_window(coop.PRIMARY_LEGS)], [180, 240, 300])
        self.assertEqual([start for start, _ in coop.legs_in_window(coop.JOINER_LEGS)], [140, 200, 260])
        ticks = [int(raw.split()[0]) for raw in lines[1:]]
        self.assertEqual(ticks, sorted(ticks))


if __name__ == "__main__":
    unittest.main()
