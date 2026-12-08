# SPDX-License-Identifier: BUSL-1.1
# docs/Scenario-rationale.md

import json
import math
import shutil
import sys
import tempfile
import unittest
from pathlib import Path

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parent))
import duel  # noqa: E402
import duel_check  # noqa: E402
import terrain_walk  # noqa: E402

EPOCH = 1000.0
GROUND = 0.5
REST = terrain_walk.REST_ABOVE_GROUND
GUARD = ("[StaticStream.Guard] vMax=28.284 horizontal=20.000 vertical=20.000 tickSeconds=0.016667 window=20 lead=6 "
         "inputDelay=7 margin=4 remoteHorizon=13 guardTicks=56 bodyRadius=0.960 G=27.359 load=118.361 evict=182.361 "
         "target=64.000 evictDelayTicks=22")
HORIZON = "[Terrain.Horizon] lead=4 inputDelay=6 configuredLead=6 configuredInputDelay=7 tick=%d"
OVER = "[Terrain.Horizon] lead=7 inputDelay=6 configuredLead=6 configuredInputDelay=7 tick=%d"
STARTED = "[OgBevy.Peer] session started"
STEP = "[PredictionSimulation] tick=%d kind=%s advance=%s"
PHANTOM = "[Machine.transition] id=2 tick=800 Idle -> HitFlinch (inbound hit, reaction=0 dwell=0.5000)"
HADOUKEN = "[Machine.transition] id=%d tick=%d Idle -> Attacking (Hadouken, projectile spawn requested) endTick=%d"
HADOUKEN_REPEAT = ("[Machine.transition] id=%d tick=%d Attacking -> Attacking (Hadouken repeat, projectile spawn "
                   "requested) endTick=%d")
EXPIRED = "[Projectile.lifetime] id=%d tick=%d slot %d expired (elapsed=0.883)"
POOL_FULL = "[Projectile.poolFull] id=%d tick=%d dropped spawn request"
PAD = "[Standin.Pad] connected entity=70v0 name=standin pad 0"
STALL = ("gap", 0.4)
SHORT = ("gap", 0.2)
FRAME = "[Test.Frame]"
OWN = {"client1": 1, "client2": 2, "client3": 3}
STEPPED = {"client1": (100, 3000), "client2": (100, 3000), "client3": (16000, 17000)}
SLOT = {1: 0, 2: 1, 3: 2}
SPEED = 4.0
WALK_METRES = 265.0
BUDGET = 77


def line(unix, target, text):
    return "%.6f %.6f INFO  %s | %s" % (unix, unix - 990.0, target, text)


def walk(sim_id, metres, anchor):
    x, z = duel.ring_point(SLOT[sim_id])
    x, z = x + anchor[0], z + anchor[2]
    samples = []
    for tick in range(120):
        samples.append((tick, x, GROUND + REST + max(0.0, 2.0 * (1.0 - tick / 40.0)), z))
    for step in range(int(metres / SPEED * 60.0)):
        x += SPEED / 60.0
        samples.append((120 + step, x, GROUND + REST, z))
    for tick in range(60):
        samples.append((samples[-1][0] + 1, x, GROUND + REST, z))
    return samples


def stand(sim_id, anchor, ticks=200):
    x, z = duel.ring_point(SLOT[sim_id])
    x, z = x + anchor[0], z + anchor[2]
    return [(tick, x, GROUND + REST + max(0.0, 2.0 * (1.0 - tick / 40.0)), z) for tick in range(ticks)]


def trace_lines(sim_id, samples, local):
    return ["[Standin.Trace] tick=%d sim_id=%d local=%d x=%.4f y=%.4f z=%.4f ground=%.4f gx=0.00000 gz=0.00000" % (
        tick, sim_id, local, x, y, z, GROUND) for tick, x, y, z in samples]


def world_line(role, k=16, reserved=8, slots=None):
    return ("[Terrain.World] role=%s cells=64 spacing=1.000 origin=0.000,0.000 heights=-6.000..6.000 encoding=f32 K=%d "
            "slots=%d bodiesPerSlot=1 targets=8 startSet=9 killPlane=-11.000 reserved=%d" % (
                role, k, k * k + reserved if slots is None else slots, reserved))


def target_lines():
    return ["[Terrain.Target] index=%d x=%.4f y=1.9000 z=%.4f held=8" % ((slot,) + duel.ring_point(slot))
            for slot in range(8)]


def anchor_chunk(anchor):
    return int(anchor[0] // 64), int(anchor[2] // 64)


def chunk_lines(anchor):
    ax, az = anchor_chunk(anchor)
    lines = ["[Terrain.Chunk] op=add coord=%d,%d slot=%d hash=0x%016x tick=0 nearest=-1.000" % (
        ax + cx, az + cz, 256 + (cx + 1) * 3 + (cz + 1), 0x1000 + cx * 31 + cz) for cx in (-1, 0, 1)
        for cz in (-1, 0, 1) if (cx, cz) != (1, 1)]
    lines.append("[Terrain.Chunk] op=add coord=%d,%d slot=3 hash=0x%016x tick=600 nearest=90.000" % (
        ax + 3, az, 0x2000))
    return lines


def late_line(anchor, cx, cz):
    ax, az = anchor_chunk(anchor)
    return "[Warning][Terrain.Late] coord=%d,%d slot=4 tick=900 nearest=20.000" % (ax + cx, az + cz)


def hit_lines():
    return ["[Machine.transition] id=1 tick=399 Idle -> Attacking seq=4 endTick=432",
            "[Machine.transition] id=2 tick=409 Idle -> HitFlinch (inbound hit, reaction=0 dwell=0.5000)",
            "[Machine.transition] id=1 tick=549 Attacking -> GuardFlinch (guard blocked)",
            "[Machine.transition] id=1 tick=709 Idle -> HitFlinch (inbound hit, reaction=0 dwell=0.5000)"]


def stepped(texts):
    lines = []
    for text in texts:
        tick = int(text.split(" tick=")[1].split(" ")[0])
        lines += [STEP % (tick, "Normal", "Normal"), text]
    return lines


def f1_start_lines(sim_id=3):
    return ["[Terrain.Start] simId=%d authorityTick=17073 predictionTick=17077 ageAtGate=0 budget=%d x=1.000 y=2.000 "
            "z=1.000 waitedFrames=0 waitedSeconds=0.000 applied=9 needed=9 posted=9" % (sim_id, BUDGET),
            "[Verbose][ResimProbe.Landing] id=%d tick=17076 class=RemoteProxy site=Discarded" % sim_id,
            "[Terrain.Registered] simId=%d tick=17081 authorityTick=17073 age=8 budget=%d" % (sim_id, BUDGET),
            "[Verbose][ResimProbe.Landing] id=%d tick=17079 class=RemoteProxy site=Behind" % sim_id,
            "[Verbose][DivergenceProbe.Correction] id=%d tick=17079 class=RemoteProxy correct=0" % sim_id,
            "[Resim.Finish] predictionTick=17082",
            "[Verbose][ResimProbe.Landing] id=%d tick=17082 class=RemoteProxy site=Behind" % sim_id,
            "[Verbose][DivergenceProbe.Correction] id=%d tick=17082 class=RemoteProxy correct=1" % sim_id,
            "[Verbose][ResimProbe.Landing] id=%d tick=17085 class=RemoteProxy site=Behind" % sim_id]


def start_lines(ids=(1, 2, 3), registered=1000, finish=1004, site="Local"):
    lines = []
    for sim_id in ids:
        x, z = duel.ring_point(SLOT[sim_id])
        lines += ["[SimHost.ClientStart] simId=%d authorityTick=%d waitedSeconds=0.010" % (sim_id, registered - 6),
                  "[Terrain.Start] simId=%d authorityTick=%d predictionTick=%d ageAtGate=0 budget=%d x=%.3f y=2.000 "
                  "z=%.3f waitedFrames=1 waitedSeconds=0.010 applied=9 needed=9 posted=9" % (
                      sim_id, registered - 6, registered - 6, BUDGET, x, z),
                  "[Terrain.Registered] simId=%d tick=%d authorityTick=%d age=6 budget=%d" % (
                      sim_id, registered, registered - 6, BUDGET),
                  "[Verbose][ResimProbe.Landing] id=%d tick=%d class=Brawler site=%s" % (sim_id, registered + 1, site),
                  "[Resim.Finish] predictionTick=%d" % finish,
                  "[Verbose][DivergenceProbe.Correction] id=%d tick=%d class=Brawler correct=0" % (sim_id, registered + 2),
                  "[Verbose][DivergenceProbe.Correction] id=%d tick=%d class=Brawler correct=1" % (sim_id, registered + 3),
                  "[Verbose][DivergenceProbe.Correction] id=%d tick=%d class=Brawler correct=0" % (
                      sim_id, registered + 200)]
    return lines


def write_log(path, role, own, texts):
    lines = [line(EPOCH - 5.0, "standin", "[Standin.Start] role=%s" % role),
             line(EPOCH - 4.9, "standin", "[Standin.Ready] role=x port=1 own_sim_id=%d after=0.1s" % own)]
    offset = 0.0
    for index, text in enumerate(texts):
        if isinstance(text, tuple):
            offset += text[1]
        else:
            lines.append(line(EPOCH + offset + index * 0.001, "og_brawler::cpp", text))
    lines.append(line(EPOCH + offset + len(texts) * 0.001, "standin", "[Standin.End] exit=0"))
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")


class Run:
    def __init__(self, metres=WALK_METRES, anchor=(0.0, 0.0, 0.0)):
        self.metres = metres
        self.anchor = list(anchor)
        self.world = {role: world_line("authority" if role == "server" else "client") for role in duel.ROLES}
        self.extra = {role: [] for role in duel.ROLES}
        self.hits = {role: hit_lines() for role in ("server",) + duel.DUELISTS}
        self.starts = {role: start_lines() for role in duel.CLIENTS}
        self.horizons = {role: [HORIZON % tick for tick in range(300, 3000, 300)] for role in duel.CLIENTS}
        self.windowed = set()
        self.combat = True
        self.projectile = [HADOUKEN % (3, 17500, 17545), EXPIRED % (3, 17553, 0)]
        self.extra["client3"] = [PAD]

    def command(self, role):
        if role == "server":
            return ["standin.exe", "--server"]
        return ["standin.exe", "--client"] + ([] if role in self.windowed else ["--headless"])

    def write(self, run_dir):
        run_dir = Path(run_dir)
        walks = {sim_id: walk(sim_id, self.metres, self.anchor) for sim_id in (1, 2)}
        joiner = stand(3, self.anchor)
        server = [self.world["server"], GUARD] + target_lines() + chunk_lines(self.anchor) + self.hits["server"]
        server += trace_lines(1, walks[1], 0) + trace_lines(2, walks[2], 0)
        server += ["[OgBevy.Brawler] spawned sim_id=3 local=0 local_index=none"] + trace_lines(3, joiner, 0)
        server += self.projectile
        write_log(run_dir / "server.log", "server", 0, server + self.extra["server"])
        for role in duel.CLIENTS:
            own = OWN[role]
            first, last = STEPPED[role]
            texts = [STARTED, self.world[role], GUARD] + target_lines() + chunk_lines(self.anchor)
            texts += [STEP % (first, "Normal", "HardResync")] + self.horizons[role]
            texts += stepped(self.hits.get(role, [])) + self.starts[role]
            texts += trace_lines(own, walks.get(own, joiner), 1) + self.extra[role]
            texts += [STEP % (last, "Normal", "Normal")]
            write_log(run_dir / ("%s.log" % role), role, own, texts)
        record = {"scenario": "duel", "epoch": EPOCH, "grid_k": 16, "combat": self.combat, "anchor": self.anchor,
                  "roles": {role: {"exit_code": 0, "command": self.command(role)} for role in duel.ROLES}}
        (run_dir / "run.json").write_text(json.dumps(record), encoding="utf-8")


class DuelCheckTest(unittest.TestCase):
    def setUp(self):
        self.dir = Path(tempfile.mkdtemp(prefix="duel_check_"))

    def tearDown(self):
        shutil.rmtree(self.dir)

    def results(self, run):
        run.write(self.dir)
        checker = duel_check.DuelChecker(self.dir)
        checker.run_checks()
        return {name: (ok, detail) for name, ok, detail in checker.results}, checker

    def failing(self, run):
        return sorted(name for name, (ok, _) in self.results(run)[0].items() if not ok)

    def test_the_clean_run_passes_every_check(self):
        results, checker = self.results(Run())
        self.assertEqual([name for name, (ok, _) in results.items() if not ok], [])
        self.assertEqual(len(results), 52)
        self.assertTrue(results["agreement:client3"][1].startswith("gated (no client stalled)"))
        self.assertEqual(checker.notes["agreement"]["client3"]["span"], (16000, 17000))

    def test_the_clean_run_passes_every_check_at_the_duels_anchor(self):
        results, checker = self.results(Run(anchor=duel.ANCHOR))
        self.assertNotEqual(duel.ANCHOR[0], 0.0)
        self.assertEqual([name for name, (ok, _) in results.items() if not ok], [])
        self.assertEqual(len(results), 52)
        row = checker.notes["starts"]["client3"]["1"]
        self.assertEqual((row["age"], row["lineage"], row["T_end_minus_T_h"]), (6, 4, 10))
        self.assertEqual((row["disagreed_after_registered"], row["first_landing"]), (1, 1001))
        self.assertEqual(checker.notes["waits"]["client1"], {"waiting_lines": 0, "max_waited_seconds": 0.01,
                                                             "max_waited_frames": 1})

    def test_a_world_line_with_another_k_or_slot_count_or_reserved_fails(self):
        for role, text in (("client2", world_line("client", k=8)), ("server", world_line("authority", slots=263)),
                           ("client3", world_line("client", reserved=9))):
            run = Run()
            run.world[role] = text
            self.assertEqual(self.failing(run), ["chunk-slots", "world-lines"] if "reserved=9" in text
                             else ["world-lines"], text)

    def test_a_peer_that_never_sees_a_duelist_hit_fails_its_hit_check(self):
        run = Run()
        run.hits["client2"] = [text for text in hit_lines() if "id=1 tick=709" not in text]
        self.assertEqual(self.failing(run), ["agreement:client2", "hits:client2"])
        run = Run()
        run.hits["server"] = [text for text in hit_lines() if "HitFlinch" not in text]
        self.assertEqual(self.failing(run), ["agreement:client1", "agreement:client2", "hits:server"])
        run.combat = False
        self.assertEqual(self.failing(run), [])

    def test_the_late_clients_one_held_projectile_is_counted_on_the_server(self):
        results, checker = self.results(Run())
        self.assertIn("count 1 (expected 1)", results["projectile-spawns"][1])
        self.assertIn(PAD, results["projectile-spawns"][1])
        self.assertEqual(checker.notes["projectile"]["spawn_ticks"], [17500])
        clean = [HADOUKEN % (3, 17500, 17545), EXPIRED % (3, 17553, 0)]
        for projectile in ([], clean + [HADOUKEN_REPEAT % (3, 17546, 17591), EXPIRED % (3, 17599, 1)],
                           clean + [HADOUKEN_REPEAT % (3, 17546, 17591)], clean[:1],
                           clean[:1] + [POOL_FULL % (3, 17500)],
                           [HADOUKEN % (1, 17500, 17545), EXPIRED % (1, 17553, 0)]):
            run = Run()
            run.projectile = projectile
            self.assertEqual(self.failing(run), ["projectile-spawns"], projectile)
        run = Run()
        run.projectile = clean + [HADOUKEN % (1, 17600, 17645), EXPIRED % (1, 17653, 1)]
        self.assertEqual(self.failing(run), [])
        run = Run()
        run.projectile = []
        self.assertIn("count 0 (expected 1)", self.results(run)[0]["projectile-spawns"][1])
        run.extra["client3"] = [PAD, HADOUKEN % (3, 17500, 17545), EXPIRED % (3, 17553, 0)]
        self.assertEqual(self.failing(run), ["projectile-spawns"])
        run.combat = False
        self.assertNotIn("projectile-spawns", self.results(run)[0])

    def test_an_end_with_no_request_of_its_own_fails_the_projectile_check(self):
        run = Run()
        run.projectile = [HADOUKEN % (3, 17500, 17545), EXPIRED % (3, 17553, 0), EXPIRED % (3, 17599, 1)]
        self.assertEqual(self.failing(run), ["projectile-spawns"])
        self.assertIn("count 1 (expected 1)", self.results(run)[0]["projectile-spawns"][1])

    def test_the_late_client_holds_the_attack_with_its_stick_back_from_a_pad_only_in_combat(self):
        plan = duel.Plan()
        press = plan.join_tick + duel.PROJECTILE_AFTER_JOIN_TICKS
        release = press + duel.PROJECTILE_HOLD_TICKS
        lines = plan.script_text(duel.LATE_CLIENT).splitlines()
        pad = plan.join_tick + duel.PROJECTILE_PAD_AFTER_JOIN_TICKS
        self.assertEqual(lines[1:], ["0 idle", "%d pad 0 connect" % pad, "%d pad 0 stick right 0 1" % press,
                                     "%d pad 0 stick left 0 -1" % press,
                                     "%d pad 0 button RightTrigger2 down" % press,
                                     "%d pad 0 button RightTrigger2 up" % release, "%d pad 0 stick left 0 0" % release,
                                     "%d pad 0 stick right 0 0" % release, "%d quit" % plan.quit_tick])
        self.assertLess(release, plan.quit_tick)
        self.assertEqual([plan.role_args(role) for role in duel.ROLES], [[], [], [], ["--devices"]])
        plain = duel.Plan(combat=False)
        self.assertEqual(plain.script_text(duel.LATE_CLIENT),
                         "# client 3 joins at tick %d, after the duelists' walk, and stands\n0 idle\n%d quit\n" % (
                             plain.join_tick, plain.quit_tick))
        self.assertEqual([plain.role_args(role) for role in duel.ROLES], [[], [], [], []])

    def test_the_late_client_joins_between_250_and_600_metres(self):
        self.assertEqual(self.failing(Run(metres=240.0)), ["late-join-distance"])
        self.assertEqual(self.failing(Run(metres=640.0)), ["late-join-distance"])
        self.assertEqual(self.failing(Run(metres=255.0)), [])

    def test_a_start_whose_t_end_is_past_the_budget_fails_condition_c(self):
        run = Run()
        run.starts["client2"] = start_lines(finish=1000 - 6 + BUDGET + 1)
        self.assertEqual(self.failing(run), ["condition-c:client2"])
        run.starts["client2"] = start_lines(finish=1000 - 6 + BUDGET)
        self.assertEqual(self.failing(run), [])

    def report(self, texts):
        write_log(self.dir / "one.log", "client", 1, texts)
        import check
        return duel_check.start_report(check.Log(self.dir / "one.log"))

    def test_t_end_is_the_next_finish_after_the_first_undiscarded_landing_logged_after_registration(self):
        run = Run()
        run.starts["client1"] = start_lines(site="Discarded")
        self.assertEqual(self.failing(run), ["condition-c:client1"])
        texts = [
            "[Verbose][ResimProbe.Landing] id=7 tick=996 class=Brawler site=Local",
            "[Resim.Finish] predictionTick=997",
            "[Terrain.Registered] simId=7 tick=1000 authorityTick=994 age=6 budget=77",
            "[Verbose][ResimProbe.Landing] id=7 tick=997 class=Brawler site=Discarded",
            "[Resim.Finish] predictionTick=999",
            "[Verbose][ResimProbe.Landing] id=8 tick=998 class=Brawler site=Local",
            "[Resim.Finish] predictionTick=1000",
            "[Verbose][ResimProbe.Landing] id=7 tick=999 class=Brawler site=Behind",
            "[Resim.Finish] predictionTick=1003",
            "[Verbose][ResimProbe.Landing] id=7 tick=1004 class=Brawler site=Local",
            "[Resim.Finish] predictionTick=1009",
            "[Verbose][DivergenceProbe.Correction] id=7 tick=999 class=Brawler correct=0",
            "[Verbose][DivergenceProbe.Correction] id=7 tick=1000 class=Brawler correct=0",
            "[Verbose][DivergenceProbe.Correction] id=7 tick=1119 class=Brawler correct=0",
            "[Verbose][DivergenceProbe.Correction] id=7 tick=1120 class=Brawler correct=0",
            "[Verbose][DivergenceProbe.Correction] id=7 tick=1050 class=Brawler correct=1",
        ]
        rows = self.report(texts)
        self.assertEqual((rows[7]["landing"], rows[7]["T_end"], rows[7]["lineage"], rows[7]["T_end_minus_T_h"]),
                         (999, 1003, 3, 9))
        self.assertEqual(rows[7]["disagreed_after_registered"], 2)
        self.assertEqual((rows[7]["first_landing"], rows[7]["disagreed_after_first_landing"]), (996, 2))

    def test_a_landing_below_the_registered_tick_logged_after_it_ends_the_start(self):
        rows = self.report(f1_start_lines())
        self.assertEqual((rows[3]["tick"], rows[3]["authorityTick"], rows[3]["landing"], rows[3]["T_end"]),
                         (17081, 17073, 17079, 17082))
        self.assertEqual((rows[3]["lineage"], rows[3]["T_end_minus_T_h"]), (1, 9))
        run = Run()
        run.starts["client1"] = start_lines(ids=(1, 2)) + f1_start_lines()
        results, checker = self.results(run)
        self.assertEqual([name for name, (ok, _) in results.items() if not ok], [])
        self.assertEqual(checker.notes["starts"]["client1"]["3"]["T_end_minus_T_h"], 9)

    def test_a_windowed_clients_excursion_in_a_window_holding_its_own_stall_is_printed_not_failed(self):
        run = Run()
        run.windowed = {"client1", "client2"}
        run.horizons["client1"] = [HORIZON % 300, STALL, HORIZON % 600, STALL, FRAME, STALL, OVER % 900,
                                   HORIZON % 1200]
        results, checker = self.results(run)
        self.assertEqual([name for name, (ok, _) in results.items() if not ok], [])
        detail = results["horizon:client1"][1]
        self.assertIn("3 stalls of 250 ms or more", detail)
        self.assertIn("in the window to tick 600 (lead 4)", detail)
        self.assertIn("in the window to tick 900 (lead 7)", detail)
        self.assertIn("in a stall window 1, outside one: []", detail)
        self.assertEqual(len(checker.notes["stall_windows"]["client1"]), 3)
        self.assertTrue(results["agreement:client1"][1].startswith("reported, not gated"))

    def test_an_excursion_in_a_stall_free_window_still_fails_a_windowed_client(self):
        for horizons in ([HORIZON % 300, STALL, HORIZON % 600, OVER % 900], [OVER % 300, HORIZON % 600],
                         [HORIZON % 300, SHORT, OVER % 600]):
            run = Run()
            run.windowed = {"client1"}
            run.horizons["client1"] = horizons
            results, _ = self.results(run)
            self.assertEqual(sorted(name for name, (ok, _) in results.items() if not ok), ["horizon:client1"],
                             horizons)
            self.assertIn("outside one: ['[Terrain.Horizon] lead=7", results["horizon:client1"][1])

    def test_a_headless_clients_excursion_inside_its_own_stall_window_still_fails(self):
        run = Run()
        run.windowed = {"client1", "client2"}
        run.horizons["client3"] = [HORIZON % 300, STALL, OVER % 600]
        results, _ = self.results(run)
        self.assertEqual(sorted(name for name, (ok, _) in results.items() if not ok), ["horizon:client3"])
        self.assertEqual(results["horizon:client3"][1], "2 windows; above the configured: ['%s']" % (
            OVER % 600).rsplit(" tick=", 1)[0])
        run.windowed = {"client3"}
        self.assertEqual(self.failing(run), [])

    def test_a_phantom_hit_on_a_client_fails_agreement_only_when_no_client_stalled(self):
        run = Run()
        run.extra["client1"] = [STEP % (800, "Normal", "Normal"), PHANTOM]
        self.assertEqual(self.failing(run), ["agreement:client1"])
        results, checker = self.results(run)
        self.assertIn("client only ['hit id=2 tick=800']", results["agreement:client1"][1])
        run.extra["client2"] = [STALL, FRAME]
        results, checker = self.results(run)
        self.assertEqual([name for name, (ok, _) in results.items() if not ok], [])
        self.assertIn("reported, not gated (stalls of 250 ms or more per client {'client1': 0, 'client2': 1, "
                      "'client3': 0})", results["agreement:client1"][1])
        self.assertEqual(checker.notes["agreement"]["client1"]["client_only"], ["hit id=2 tick=800"])

    def test_a_missing_block_on_a_client_fails_agreement(self):
        run = Run()
        run.hits["client2"] = [text for text in hit_lines() if "GuardFlinch" not in text]
        results, _ = self.results(run)
        self.assertEqual(sorted(name for name, (ok, _) in results.items() if not ok), ["agreement:client2"])
        self.assertIn("authority only ['block id=1 tick=549'], client only []", results["agreement:client2"][1])

    def test_agreement_reads_the_final_pass_of_each_tick(self):
        run = Run()
        run.extra["client1"] = [STEP % (800, "Normal", "Normal"), PHANTOM, "[Resim.Pre] tick=800",
                                STEP % (409, "Stall", "Stall"), STEP % (801, "Stall", "Stall")]
        self.assertEqual(self.failing(run), [])
        run.extra["client1"] = [STEP % (800, "Normal", "Normal"), "[Resim.Pre] tick=800", PHANTOM]
        self.assertEqual(self.failing(run), ["agreement:client1"])
        run.extra["client1"] = ["[Resim.Pre] tick=409"]
        self.assertEqual(self.failing(run), ["agreement:client1"])
        run.extra["client1"] = [STEP % (409, "Skip", "Skip")]
        self.assertEqual(self.failing(run), ["agreement:client1"])
        run.extra["client1"] = []
        run.combat = False
        self.assertEqual(len(self.results(run)[0]), 45)

    def test_one_waiting_line_fails_the_run(self):
        run = Run()
        run.extra["client3"] = ["[Warning][SimHost.ClientStart] simId=1 waits to start: seconds=1.0 held=1"]
        self.assertEqual(self.failing(run), ["no-waits:client3"])

    def test_a_late_onset_within_g_of_a_start_fails_and_one_far_away_fails_only_late(self):
        run = Run()
        run.extra["client1"] = ["[Warning][Terrain.Late] coord=1,1 slot=4 tick=900 nearest=20.000"]
        self.assertEqual(self.failing(run), ["late", "late-near-starts:client1"])
        run = Run()
        run.extra["client1"] = ["[Warning][Terrain.Late] coord=5,0 slot=5 tick=900 nearest=20.000"]
        self.assertEqual(self.failing(run), ["late"])

    def test_at_the_duels_anchor_a_late_onset_at_a_start_fails_and_one_beyond_g_fails_only_late(self):
        anchor = duel.ANCHOR
        sx, sz = duel.ring_point(SLOT[1])
        cx, cz = int(sx // 64), int(sz // 64)
        run = Run(anchor=anchor)
        run.extra["client1"] = [late_line(anchor, cx, cz)]
        self.assertEqual(self.failing(run), ["late", "late-near-starts:client1"])
        far = cx + 2
        self.assertGreater(far * 64 - max(duel.ring_point(slot)[0] for slot in SLOT.values()), 27.359)
        run = Run(anchor=anchor)
        run.extra["client1"] = [late_line(anchor, far, cz)]
        self.assertEqual(self.failing(run), ["late"])

    def test_a_walk_with_fewer_than_three_chunk_edges_fails_crossings(self):
        self.assertEqual(self.failing(Run(metres=100.0)), ["crossings:client1", "crossings:client2",
                                                           "late-join-distance"])


if __name__ == "__main__":
    unittest.main()
