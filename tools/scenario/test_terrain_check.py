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
import terrain_check  # noqa: E402
import terrain_walk  # noqa: E402

EPOCH = 1000.0
GROUND = 0.5
REST = terrain_walk.REST_ABOVE_GROUND
GUARD = ("[StaticStream.Guard] vMax=28.284 horizontal=20.000 vertical=20.000 tickSeconds=0.016667 window=20 lead=6 "
         "inputDelay=7 margin=4 remoteHorizon=13 guardTicks=56 bodyRadius=0.960 G=27.359 load=118.361 evict=182.361 "
         "target=64.000 evictDelayTicks=22")
HORIZON = "[Terrain.Horizon] lead=4 inputDelay=6 configuredLead=6 configuredInputDelay=7 tick=%d"
S = "server.log"
C = "client1.log"
SLOPE = 0.3
SLOPE_X = (100.0, 120.0)
GUARD_ZERO = GUARD.replace("G=27.359", "G=0.001")


def line(unix, target, text):
    return "%.6f %.6f INFO  %s | %s" % (unix, unix - 990.0, target, text)


def path():
    points = [(58.0, 58.0)] * 60
    x, z = 58.0, 58.0
    for dx, dz, ticks in ((1.0, 0.0, 600), (0.0, 1.0, 600), (-math.sqrt(0.5), -math.sqrt(0.5), 900), (1.0, 0.0, 5400)):
        for _ in range(ticks):
            x += dx / 60.0
            z += dz / 60.0
            points.append((x, z))
    return points


def on_slope(x):
    return SLOPE_X[0] <= x < SLOPE_X[1]


def slope_rise(x, flat_on_slope=False):
    if not on_slope(x) or flat_on_slope:
        return 0.0
    return terrain_walk.CAPSULE_RADIUS * (math.sqrt(1.0 + SLOPE * SLOPE) - 1.0)


def trace(points, drop_from=2.0, land_ticks=40, flat_on_slope=False):
    samples = []
    for tick, (x, z) in enumerate(points):
        above = REST + max(0.0, drop_from * (1.0 - tick / land_ticks)) + slope_rise(x, flat_on_slope)
        samples.append((tick, x, GROUND + above, z, "%.4f" % GROUND))
    return samples


def trace_lines(samples, local):
    return ["[Standin.Trace] tick=%d sim_id=1 local=%d x=%.4f y=%.4f z=%.4f ground=%s gx=%.5f gz=0.00000" % (
        tick, local, x, y, z, ground, SLOPE if on_slope(x) else 0.0) for tick, x, y, z, ground in samples]


def chunk_lines(streamed_tick=600, nearest=90.0):
    lines = ["[Terrain.Chunk] op=add coord=%d,%d slot=%d hash=0x%016x tick=0 nearest=-1.000" % (
        cx, cz, (cx % 8) + 8 * (cz % 8), 0x1000 + cx * 31 + cz) for cx in (0, 1) for cz in (0, 1)]
    lines.append("[Terrain.Chunk] op=add coord=3,0 slot=3 hash=0x%016x tick=%d nearest=%.3f" % (0x2000, streamed_tick,
                                                                                               nearest))
    return lines


def write_log(path, role, own, texts):
    lines = [line(EPOCH - 5.0, "standin", "[Standin.Start] role=%s" % role),
             line(EPOCH - 4.9, "standin", "[Standin.Ready] role=x port=1 own_sim_id=%d after=0.1s" % own),
             line(EPOCH - 4.8, "og_brawler::cpp",
                  "[Terrain.World] role=%s cells=64 spacing=1.000 origin=0.000,0.000 heights=-6.000..6.000" % role)]
    lines += [line(EPOCH + index * 0.001, "og_brawler::cpp", text) for index, text in enumerate(texts)]
    lines.append(line(EPOCH + 200.0, "standin", "[Standin.End] exit=0"))
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")


def write_run(run_dir, server_samples=None, client_samples=None, server_extra=(), client_extra=(),
              server_chunks=None, client_chunks=None, client_guard=GUARD, horizons=None, codes=None, server_guard=GUARD):
    run_dir = Path(run_dir)
    points = path()
    server_samples = trace(points) if server_samples is None else server_samples
    if client_samples is None:
        client_samples = [(tick, 0.0, 0.06, 0.0, "1.0000") for tick in range(3)] + trace(points)[3:]
    horizons = [HORIZON % tick for tick in range(300, 8100, 300)] if horizons is None else horizons
    write_log(run_dir / S, "authority", 0, [server_guard] + (chunk_lines() if server_chunks is None else server_chunks)
              + trace_lines(server_samples, 0) + list(server_extra))
    write_log(run_dir / C, "client", 1, ([client_guard] if client_guard else [])
              + (chunk_lines() if client_chunks is None else client_chunks) + horizons
              + trace_lines(client_samples, 1) + list(client_extra))
    roles = {role: {"exit_code": 0} for role in terrain_walk.ROLES}
    for role, code in (codes or {}).items():
        roles[role]["exit_code"] = code
    (run_dir / "run.json").write_text(json.dumps({"scenario": "terrain_walk", "epoch": EPOCH, "roles": roles}),
                                      encoding="utf-8")


def edit(path, old, new):
    text = path.read_text(encoding="utf-8")
    assert old in text, old
    path.write_text(text.replace(old, new, 1), encoding="utf-8")


def shifted(samples, from_tick, dy=0.0, dx=0.0, ground=None):
    return [(tick, x + (dx if tick >= from_tick else 0.0), y + (dy if tick == from_tick else 0.0), z,
             ground if (ground is not None and tick == from_tick) else g) for tick, x, y, z, g in samples]


def no_corner_path():
    points = [(58.0, 58.0)] * 60
    x, z = 58.0, 58.0
    for dx, dz, ticks in ((1.0, 0.0, 600), (0.0, 1.0, 600), (-1.0, 0.0, 600), (0.0, -1.0, 600), (1.0, 0.0, 5400)):
        for _ in range(ticks):
            x += dx / 60.0
            z += dz / 60.0
            points.append((x, z))
    return points


def one_corner_path():
    points = [(58.0, 58.0)] * 60
    x, z = 58.0, 58.0
    for _ in range(len(path()) - 60):
        if x < 70.0:
            x += math.sqrt(0.5) / 60.0
            z += math.sqrt(0.5) / 60.0
        points.append((x, z))
    return points


POINTS = path()
POISONS = [
    ("the client exits 4", ["exit-codes"], lambda d: write_run(d, codes={"client1": 4})),
    ("an OG_CHECK in the server log", ["no-og-check-failed"],
     lambda d: write_run(d, server_extra=["OG_CHECK failed: x"])),
    ("an OG_CHECK in the client's output", ["no-og-check-failed"],
     lambda d: (write_run(d), (d / "client1.out.txt").write_text("OG_CHECK failed: y\n", encoding="utf-8"))),
    ("the client logs no guard line", ["guard"], lambda d: write_run(d, client_guard="")),
    ("the guard's G is not its inputs' (G = 0)", ["guard"],
     lambda d: write_run(d, client_guard=GUARD.replace("G=27.359", "G=0.001"))),
    ("both peers log G = 0.001 (one line, not the formula's G)", ["guard"],
     lambda d: write_run(d, server_guard=GUARD_ZERO, client_guard=GUARD_ZERO)),
    ("both peers log G = 0.001, and an insert 10 m from a body", ["guard", "rule-r-inserts"],
     lambda d: write_run(d, server_guard=GUARD_ZERO, client_guard=GUARD_ZERO, client_chunks=chunk_lines(nearest=10.0))),
    ("the peers' guard lines differ", ["guard"],
     lambda d: write_run(d, client_guard=GUARD.replace("evict=182.361", "evict=190.000"))),
    ("no horizon windows", ["horizon"], lambda d: write_run(d, horizons=[])),
    ("a lead above the configured one", ["horizon"],
     lambda d: write_run(d, horizons=[HORIZON.replace("lead=4", "lead=7") % 300])),
    ("an input delay above the configured one", ["horizon"],
     lambda d: write_run(d, horizons=[HORIZON.replace("inputDelay=6", "inputDelay=8") % 300])),
    ("one coordinate hashes differently on the client", ["chunk-hashes"],
     lambda d: write_run(d, client_chunks=[t.replace("hash=0x0000000000002000", "hash=0x0000000000002001")
                                           for t in chunk_lines()])),
    ("no coordinate loaded on both peers", ["chunk-hashes", "streamed"],
     lambda d: write_run(d, client_chunks=[])),
    ("the server streams nothing after its start set", ["streamed"],
     lambda d: write_run(d, server_chunks=chunk_lines(streamed_tick=0))),
    ("an insert with a body within G", ["rule-r-inserts"],
     lambda d: write_run(d, client_chunks=chunk_lines(nearest=10.0))),
    ("a late chunk on the server", ["late"],
     lambda d: write_run(d, server_extra=["[Warning][Terrain.Late] coord=1,1 slot=9 tick=5 nearest=3.000"])),
    ("a late chunk on the client", ["late"],
     lambda d: write_run(d, client_extra=["[Warning][Terrain.Late] coord=1,1 slot=9 tick=5 nearest=3.000"])),
    ("a slot collision on the client", ["slot-collisions"],
     lambda d: write_run(d, client_extra=["[Warning][Terrain.SlotCollision] coord=8,0 slot=0 holder=0,0 tick=5"])),
    ("the client never reaches its spawn", ["client-settles", "no-fall-through:client1", "grounded-height:client1"],
     lambda d: write_run(d, client_samples=[(t, x + 5.0, y, z, g) for t, x, y, z, g in trace(POINTS)])),
    ("the client reaches its spawn after 700 samples", ["client-settles"],
     lambda d: write_run(d, client_samples=[(t, 0.0, 0.06, 0.0, "1.0000") for t in range(700)]
                         + [(t + 700, x, y, z, g) for t, x, y, z, g in trace(POINTS)])),
    ("the server's root below the surface", ["no-fall-through:server", "grounded-height:server"],
     lambda d: write_run(d, server_samples=shifted(trace(POINTS), 900, dy=-(REST + 0.02)))),
    ("the server's capsule bottom below the surface, its root above", ["no-fall-through:server",
                                                                       "grounded-height:server"],
     lambda d: write_run(d, server_samples=shifted(trace(POINTS), 900, dy=-(REST - 0.9)))),
    ("a server sample off the terrain", ["no-fall-through:server"],
     lambda d: write_run(d, server_samples=shifted(trace(POINTS), 900, ground="none"))),
    ("the client's capsule bottom below the surface", ["no-fall-through:client1", "grounded-height:client1"],
     lambda d: write_run(d, client_samples=shifted([(t, 0.0, 0.06, 0.0, "1.0000") for t in range(3)]
                                                   + trace(POINTS)[3:], 900, dy=-(REST - 0.9)))),
    ("a spawn only 1 m above its rest height", ["drop"],
     lambda d: write_run(d, server_samples=trace(POINTS, drop_from=1.0))),
    ("a landing after 200 ticks", ["drop"], lambda d: write_run(d, server_samples=trace(POINTS, land_ticks=200))),
    ("a server sample 2 cm above its rest height", ["grounded-height:server"],
     lambda d: write_run(d, server_samples=shifted(trace(POINTS), 900, dy=0.02))),
    ("a client sample 2 cm above its rest height", ["grounded-height:client1"],
     lambda d: write_run(d, client_samples=shifted([(t, 0.0, 0.06, 0.0, "1.0000") for t in range(3)]
                                                   + trace(POINTS)[3:], 900, dy=0.02))),
    ("a walk with no corner", ["crossings"], lambda d: write_run(d, server_samples=trace(no_corner_path()))),
    ("a walk through one corner only", ["crossings"], lambda d: write_run(d, server_samples=trace(one_corner_path()))),
    ("a sloped stretch at the flat rest height", ["grounded-height:server"],
     lambda d: write_run(d, server_samples=trace(POINTS, flat_on_slope=True))),
    ("a walk inside one chunk", ["crossings"],
     lambda d: write_run(d, server_samples=trace([(10.0, 10.0)] * len(POINTS)),
                         client_samples=[(t, 0.0, 0.06, 0.0, "1.0000") for t in range(3)]
                         + trace([(10.0, 10.0)] * len(POINTS))[3:])),
]


class TerrainCheckTest(unittest.TestCase):
    def setUp(self):
        self.dir = Path(tempfile.mkdtemp(prefix="og_scenario_terrain_check_"))
        write_run(self.dir)

    def tearDown(self):
        shutil.rmtree(self.dir, ignore_errors=True)

    def failed(self):
        checker = terrain_check.TerrainChecker(self.dir)
        checker.run_checks()
        return sorted(name for name, ok, _ in checker.results if not ok)

    def test_the_synthetic_run_passes_every_check(self):
        checker = terrain_check.TerrainChecker(self.dir)
        self.assertTrue(checker.run_checks(), [r for r in checker.results if not r[1]])
        self.assertEqual(len(checker.results), 16)

    def test_each_poison_fails_exactly_its_own_checks(self):
        checker = terrain_check.TerrainChecker(self.dir)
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

    def test_the_guard_formula_is_the_policys(self):
        match = terrain_check.GUARD.search(GUARD)
        self.assertAlmostEqual(terrain_check.guard_metres(match), 27.359, places=3)

    def test_the_walk_crosses_three_edges_and_a_corner(self):
        script = terrain_walk.script_text("client1").splitlines()
        self.assertEqual(script[1], "0 idle")
        self.assertEqual(script[-1], "%d quit" % terrain_walk.SCRIPT_TICKS)
        edges, corners = terrain_check.crossings(
            [terrain_check.Sample(terrain_check.TRACE.search(text)) for text in trace_lines(trace(POINTS), 1)],
            (0.0, 0.0), 64.0)
        self.assertGreaterEqual(edges, 3)
        self.assertGreaterEqual(corners, 1)


if __name__ == "__main__":
    unittest.main()
