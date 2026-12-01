# SPDX-License-Identifier: BUSL-1.1
# docs/Scenario-rationale.md

TICKS_PER_SECOND = 60.0
SCRIPT_TICKS = 600
JOIN_TICK = 120
LEAVE_TICK = 360
SERVER_QUIT_TICK = 720
INPUT_WINDOW = (130, 350)
WARMUP_SECONDS = 2.0
GIVE_UP_SECONDS = 30.0
LEG_TICKS = 60
LEG_MOVE_TICKS = 50
MAX_PLAYERS = 8
MAX_LOCAL_PLAYERS = 4

ROLES = ("server", "client1", "client2")
CLIENTS = ("client1", "client2")

# Player 0 of client 1 walks along x only, starting toward -x, so it never closes on the joiner, which og-brawler's
# seat policy places 1.5 m toward +x of it; the joiner walks along z only. Each axis is one player's.
PRIMARY_LEGS = tuple((start, (-1, 0) if leg % 2 == 0 else (1, 0))
                     for leg, start in enumerate(range(0, SCRIPT_TICKS, LEG_TICKS)))
JOINER_LEGS = ((140, (0, 1)), (200, (0, -1)), (260, (0, 1)))


def seconds_of(tick):
    return tick / TICKS_PER_SECOND


def legs_in_window(legs):
    first, last = INPUT_WINDOW
    return [(start, direction) for start, direction in legs if start >= first and start + LEG_MOVE_TICKS <= last]


def script_text(role):
    if role == "server":
        return "# the authority sends no input; it quits after the clients\n%d quit\n" % SERVER_QUIT_TICK
    if role == "client2":
        return "# client 2 watches: one player, standing\n0 idle\n%d quit\n" % SCRIPT_TICKS
    steps = []
    for start, (x, z) in PRIMARY_LEGS:
        steps.append((start, 1, "move %d %d" % (x, z)))
        steps.append((min(start + LEG_MOVE_TICKS, SCRIPT_TICKS), 1, "idle"))
    steps.append((JOIN_TICK, 0, "join_local"))
    for start, (x, z) in JOINER_LEGS:
        steps.append((start, 2, "local 1 move %d %d" % (x, z)))
        steps.append((start + LEG_MOVE_TICKS, 2, "local 1 idle"))
    steps.append((LEAVE_TICK, 0, "leave_local"))
    lines = ["# client 1: player 0 walks legs along x from tick 0; player 1 joins at %d, walks legs along z and leaves at "
             "%d" % (JOIN_TICK, LEAVE_TICK)]
    lines += ["%d %s" % (tick, text) for tick, _, text in sorted(steps)]
    lines.append("%d quit" % SCRIPT_TICKS)
    return "\n".join(lines) + "\n"
