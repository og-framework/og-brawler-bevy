# SPDX-License-Identifier: BUSL-1.1
# docs/Scenario-rationale.md

TICKS_PER_SECOND = 60.0
WARMUP_SECONDS = 2.0
GIVE_UP_SECONDS = 30.0

ROLES = ("server", "client1", "client2")
CLIENTS = ("client1", "client2")

START_TICK = 120
STOP_TICK = 720
RESTART_TICK = 960
CLIENT_QUIT_TICK = 1440
SERVER_QUIT_TICK = 1560

SERVER_ARGS = ["--host-spawns"]


def seconds_of(tick):
    return tick / TICKS_PER_SECOND


def script_text(role):
    if role == "server":
        return ("# the host seats both clients at %d, removes them at %d and seats them again at %d\n"
                "%d match start\n%d match stop\n%d match start\n%d quit\n" % (
                    START_TICK, STOP_TICK, RESTART_TICK, START_TICK, STOP_TICK, RESTART_TICK, SERVER_QUIT_TICK))
    return "# %s stands through both matches\n0 idle\n%d quit\n" % (role, CLIENT_QUIT_TICK)
