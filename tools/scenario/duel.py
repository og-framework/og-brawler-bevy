# SPDX-License-Identifier: BUSL-1.1
# docs/Scenario-rationale.md

import math

import terrain_walk

TICKS_PER_SECOND = 60.0
WARMUP_SECONDS = 2.0
GIVE_UP_SECONDS = 30.0

ROLES = ("server", "client1", "client2", "client3")
CLIENTS = ("client1", "client2", "client3")
DUELISTS = ("client1", "client2")
LATE_CLIENT = "client3"

TERRAIN_SEED = terrain_walk.TERRAIN_SEED
ANCHOR = terrain_walk.TEST_ANCHOR
GRID_K = 16
BIND = "0.0.0.0"
SPAWN_SLOTS = 8
SPAWN_RADIUS = 3.0
MIN_SPAWN_DISTANCE = 250.0
MAX_SPAWN_DISTANCE = 600.0

SETTLE_TICKS = 240
ATTACK_HOLD_TICKS = 10
WALK_START_TICK = 780
WALK_SECONDS = 265.0
JOIN_AFTER_WALK_TICKS = 60
LATE_CLIENT_TICKS = 1800
SERVER_AFTER_TICKS = 120
PROJECTILE_PAD_AFTER_JOIN_TICKS = 120
PROJECTILE_AFTER_JOIN_TICKS = 600
PROJECTILE_HOLD_TICKS = 10


def seconds_of(tick):
    return tick / TICKS_PER_SECOND


def ring_point(slot, centre=terrain_walk.SPAWN_CENTRE):
    angle = 2.0 * math.pi * slot / SPAWN_SLOTS
    return centre[0] + SPAWN_RADIUS * math.cos(angle), centre[1] + SPAWN_RADIUS * math.sin(angle)


def aim_between(source_slot, target_slot):
    (ax, az), (bx, bz) = ring_point(source_slot), ring_point(target_slot)
    length = math.hypot(bx - ax, bz - az)
    return (bx - ax) / length, (bz - az) / length


AIM_1_TO_2 = aim_between(0, 1)
AIM_2_TO_1 = aim_between(1, 0)


def walk_ticks_of(seconds):
    ticks = seconds * TICKS_PER_SECOND
    if not math.isfinite(ticks) or ticks < 1.0 or ticks != round(ticks):
        raise ValueError("%g s: the walk is a positive whole number of %g Hz ticks" % (seconds, TICKS_PER_SECOND))
    return int(round(ticks))


class Plan:
    def __init__(self, walk_seconds=WALK_SECONDS, combat=True):
        self.walk_ticks = walk_ticks_of(walk_seconds)
        self.combat = combat
        self.walk_end_tick = WALK_START_TICK + self.walk_ticks
        self.join_tick = self.walk_end_tick + JOIN_AFTER_WALK_TICKS
        self.quit_tick = self.join_tick + LATE_CLIENT_TICKS
        self.server_quit_tick = self.quit_tick + SERVER_AFTER_TICKS

    def combat_steps(self):
        hold = ATTACK_HOLD_TICKS
        return (
            ("client1", 240, "attack right", AIM_1_TO_2), ("client1", 240 + hold, "idle", None),
            ("client2", 360, "guard", AIM_2_TO_1),
            ("client1", 380, "attack left", AIM_1_TO_2), ("client1", 380 + hold, "idle", None),
            ("client2", 480, "idle", None),
            ("client2", 540, "attack right", AIM_2_TO_1), ("client2", 540 + hold, "idle", None),
            ("client1", 660, "attack left", AIM_1_TO_2), ("client1", 660 + hold, "idle", None),
        )

    def projectile_steps(self):
        if not self.combat:
            return ()
        pad = self.join_tick + PROJECTILE_PAD_AFTER_JOIN_TICKS
        press = self.join_tick + PROJECTILE_AFTER_JOIN_TICKS
        release = press + PROJECTILE_HOLD_TICKS
        return (
            (pad, "pad 0 connect"),
            (press, "pad 0 stick right 0 1"), (press, "pad 0 stick left 0 -1"),
            (press, "pad 0 button RightTrigger2 down"),
            (release, "pad 0 button RightTrigger2 up"), (release, "pad 0 stick left 0 0"),
            (release, "pad 0 stick right 0 0"),
        )

    def role_args(self, role):
        return ["--devices"] if role == LATE_CLIENT and self.projectile_steps() else []

    def script_text(self, role):
        if role == "server":
            return "# the authority sends no input; it quits after the clients\n%d quit\n" % self.server_quit_tick
        if role == LATE_CLIENT:
            steps = "".join("%d %s\n" % step for step in self.projectile_steps())
            return "# client 3 joins at tick %d, after the duelists' walk, and stands%s\n0 idle\n%s%d quit\n" % (
                self.join_tick, "; it throws one held projectile from its pad" if steps else "", steps, self.quit_tick)
        lines = ["# %s: stand %d ticks, %s, walk +x %d ticks from tick %d, stand" % (
            role, SETTLE_TICKS, "duel" if self.combat else "no duel (--no-combat)", self.walk_ticks, WALK_START_TICK),
            "0 idle"]
        if self.combat:
            for owner, tick, command, aim in self.combat_steps():
                if owner == role:
                    lines.append("%d %s" % (tick, command) if aim is None else "%d %s %.6f %.6f" % (tick, command, *aim))
        lines.append("%d move 1 0" % WALK_START_TICK)
        lines.append("%d idle" % self.walk_end_tick)
        lines.append("%d quit" % self.quit_tick)
        return "\n".join(lines) + "\n"


def spawn_points(anchor=ANCHOR):
    centre = terrain_walk.spawn_centre_at(anchor)
    return [ring_point(slot, centre) for slot in range(SPAWN_SLOTS)]


def peer_args(grid_k=GRID_K, anchor=ANCHOR):
    args = terrain_walk.terrain_args(TERRAIN_SEED, anchor)
    if grid_k is not None:
        args += ["--grid-k", str(grid_k)]
    return args
