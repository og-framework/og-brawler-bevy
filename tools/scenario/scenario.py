# SPDX-License-Identifier: BUSL-1.1
# docs/Scenario-rationale.md

TICKS_PER_SECOND = 60.0
SCRIPT_TICKS = 600
LEAVE_TICK = 240
REJOIN_TICK = 300
SERVER_QUIT_TICK = 720
WARMUP_SECONDS = 2.0
GIVE_UP_SECONDS = 30.0
LEG_TICKS = 60
LEG_MOVE_TICKS = 50

ROLES = ("server", "client1", "client2a", "client2b")
CLIENTS = ("client1", "client2a", "client2b")

STARTUP_TAGS = ("[SimHost.Mode]", "[SimNet.Host]", "[LatencyKnobs]", "[ClockSource.Config]", "[SimHost.Backend]",
                "[SimHost.Frame]")

DIRECTIONS = ((1, 0), (0, 1), (-1, 0), (0, -1))


def seconds_of(tick):
    return tick / TICKS_PER_SECOND


def client_window(role):
    if role == "client1":
        return 0, SCRIPT_TICKS
    if role == "client2a":
        return 0, LEAVE_TICK
    return REJOIN_TICK, SCRIPT_TICKS


def script_text(role):
    if role == "server":
        return "# the authority sends no input; it quits after the clients\n%d quit\n" % SERVER_QUIT_TICK
    first, last = client_window(role)
    rotation = CLIENTS.index(role)
    lines = ["# %s: legs of %d ticks, %d moving and %d idle, from tick %d" % (role, LEG_TICKS, LEG_MOVE_TICKS,
                                                                              LEG_TICKS - LEG_MOVE_TICKS, first)]
    for leg, start in enumerate(range(first, last, LEG_TICKS)):
        x, z = DIRECTIONS[(leg + rotation) % len(DIRECTIONS)]
        lines.append("%d move %d %d" % (start, x, z))
        lines.append("%d idle" % min(start + LEG_MOVE_TICKS, last))
    lines.append("%d quit" % last)
    return "\n".join(lines) + "\n"
