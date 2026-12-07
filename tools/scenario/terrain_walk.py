# SPDX-License-Identifier: BUSL-1.1
# docs/Scenario-rationale.md

import math

TICKS_PER_SECOND = 60.0
WARMUP_SECONDS = 2.0
GIVE_UP_SECONDS = 30.0

ROLES = ("server", "client1")
CLIENTS = ("client1",)

TERRAIN_SEED = 7
SPAWN_CENTRE = (55.0, 58.0)
ORIGIN_ANCHOR = (0.0, 0.0, 0.0)
TEST_ANCHOR = (29952.0, 0.0, 29952.0)
DROP_METRES = 2.0
REST_ABOVE_GROUND = 1.06
SPAWN_CLEARANCE = REST_ABOVE_GROUND + DROP_METRES
CAPSULE_HALF_HEIGHT = 0.96
CAPSULE_RADIUS = 0.42

STAND_TICKS = 300
LAST_LEG_TICKS = 5400


def legs_of(last_leg_ticks):
    return (
        (STAND_TICKS, (1.0, 0.0), 600),
        (STAND_TICKS + 600, (0.0, 1.0), 600),
        (STAND_TICKS + 1200, (-0.7071, -0.7071), 900),
        (STAND_TICKS + 2100, (1.0, 0.0), last_leg_ticks),
    )


LEGS = legs_of(LAST_LEG_TICKS)
WALK_END_TICK = LEGS[-1][0] + LEGS[-1][2]
SCRIPT_TICKS = WALK_END_TICK + STAND_TICKS
SERVER_QUIT_TICK = SCRIPT_TICKS + 120


def last_leg_ticks_of(seconds):
    ticks = seconds * TICKS_PER_SECOND
    if not math.isfinite(ticks) or ticks < 1.0 or ticks != round(ticks):
        raise ValueError("%g s: the last leg is a positive whole number of %g Hz ticks" % (seconds, TICKS_PER_SECOND))
    return int(round(ticks))


def set_last_leg_seconds(seconds):
    global LAST_LEG_TICKS, LEGS, WALK_END_TICK, SCRIPT_TICKS, SERVER_QUIT_TICK
    LAST_LEG_TICKS = last_leg_ticks_of(seconds)
    LEGS = legs_of(LAST_LEG_TICKS)
    WALK_END_TICK = LEGS[-1][0] + LEGS[-1][2]
    SCRIPT_TICKS = WALK_END_TICK + STAND_TICKS
    SERVER_QUIT_TICK = SCRIPT_TICKS + 120


def seconds_of(tick):
    return tick / TICKS_PER_SECOND


def spawn_centre_at(anchor):
    return (anchor[0] + SPAWN_CENTRE[0], anchor[2] + SPAWN_CENTRE[1])


def terrain_args(seed, anchor=ORIGIN_ANCHOR, spawn_anchor=None, anchor_range=None):
    centre = spawn_centre_at(anchor if spawn_anchor is None else spawn_anchor)
    args = ["--terrain-seed", str(seed), "--spawn-centre", "%.17g,%.17g" % centre,
            "--spawn-clearance", "%g" % SPAWN_CLEARANCE]
    if tuple(anchor) != ORIGIN_ANCHOR:
        args += ["--anchor", "%.17g,%.17g,%.17g" % tuple(anchor)]
    if anchor_range is not None:
        args += ["--anchor-range", "%g" % anchor_range]
    return args


def script_text(role):
    if role == "server":
        return "# the authority sends no input; it quits after the client\n%d quit\n" % SERVER_QUIT_TICK
    lines = ["# client 1: stand %d ticks, walk across chunk edges and through a corner, stand %d ticks" % (
        STAND_TICKS, STAND_TICKS), "0 idle"]
    for start, (x, z), _ in LEGS:
        lines.append("%d move %g %g" % (start, x, z))
    lines.append("%d idle" % WALK_END_TICK)
    lines.append("%d quit" % SCRIPT_TICKS)
    return "\n".join(lines) + "\n"
