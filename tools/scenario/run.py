# SPDX-License-Identifier: BUSL-1.1
# docs/Scenario-rationale.md

import argparse
import csv
import io
import json
import math
import os
import re
import socket
import subprocess
import sys
import time
from pathlib import Path

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parent))
import coop  # noqa: E402
import duel  # noqa: E402
import host_match  # noqa: E402
import scenario  # noqa: E402
import terrain_walk  # noqa: E402

BUSY_PROCESS = re.compile(
    r"^(wow.*|overwatch.*|diablo.*|d4.*|hearthstone.*|sc2.*|starcraft.*|heroesofthestorm.*|cod.*|"
    r"unrealeditor.*|ue4editor.*)\.exe$", re.IGNORECASE)
OTHER_SEED = "a5" * 32


def tasklist():
    text = subprocess.run(["tasklist", "/FO", "CSV", "/NH"], capture_output=True, text=True, check=True).stdout
    return [(row[0], row[1]) for row in csv.reader(io.StringIO(text)) if len(row) >= 2]


def busy_processes(processes):
    return sorted({"%s (pid %s)" % (name, pid) for name, pid in processes if BUSY_PROCESS.match(name)})


def udp_ports_in_use():
    text = subprocess.run(["netstat", "-ano", "-p", "UDP"], capture_output=True, text=True, check=True).stdout
    ports = set()
    for line in text.splitlines():
        fields = line.split()
        if len(fields) >= 2 and fields[0] == "UDP" and ":" in fields[1]:
            port = fields[1].rsplit(":", 1)[1]
            if port.isdigit():
                ports.add(int(port))
    return ports


def free_udp_port():
    in_use = udp_ports_in_use()
    for _ in range(50):
        probe = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        try:
            probe.bind(("127.0.0.1", 0))
            port = probe.getsockname()[1]
        finally:
            probe.close()
        if port not in in_use:
            return port
    raise RuntimeError("no free 127.0.0.1 UDP port in 50 tries")


def find_line(path, needle):
    try:
        with open(path, "r", encoding="utf-8", errors="replace") as log:
            for line in log:
                if needle in line:
                    return line.rstrip("\n")
    except FileNotFoundError:
        return None
    return None


def wait_for_line(path, needle, process, limit):
    end = time.time() + limit
    while time.time() < end:
        line = find_line(path, needle)
        if line is not None:
            return line
        if process.poll() is not None:
            return find_line(path, needle)
        time.sleep(0.02)
    return None


def write_atomically(path, text):
    temporary = path.with_suffix(path.suffix + ".tmp")
    temporary.write_text(text, encoding="utf-8", newline="\n")
    os.replace(temporary, path)


class Launcher:
    def __init__(self, exe, repo, run_dir, tag, epoch_file, server_port, bad_seed, extra_args=None,
                 server_address="127.0.0.1", bind="127.0.0.1"):
        self.exe = exe
        self.repo = repo
        self.run_dir = run_dir
        self.tag = tag
        self.epoch_file = epoch_file
        self.server_port = server_port
        self.bad_seed = bad_seed
        self.extra_args = extra_args or {}
        self.server_address = server_address
        self.bind = bind
        self.processes = {}
        self.records = {}

    def launch(self, role):
        script = self.run_dir / "scripts" / ("%s.txt" % role)
        command = [str(self.exe)]
        if role == "server":
            command += ["--server", "--port", str(self.server_port)]
        else:
            command += ["--client", "--connect", "%s:%d" % (self.server_address, self.server_port), "--headless"]
        command += ["--bind", self.bind, "--tag", self.tag, "--role", role, "--script", str(script),
                    "--epoch-file", str(self.epoch_file)]
        if role == self.bad_seed:
            command += ["--seed", OTHER_SEED]
        command += self.extra_args.get(role, [])
        out = open(self.run_dir / ("%s.out.txt" % role), "w", encoding="utf-8")
        process = subprocess.Popen(command, cwd=self.repo, stdout=out, stderr=subprocess.STDOUT,
                                   stdin=subprocess.DEVNULL)
        self.processes[role] = (process, out)
        self.records[role] = {"command": command, "pid": process.pid, "launched_unix": time.time(),
                              "exit_code": None, "killed": False}
        print("%s launched role=%s pid=%d" % (time.strftime("%H:%M:%S"), role, process.pid), flush=True)
        return process

    def log_of(self, role):
        return self.run_dir / ("%s.log" % role)

    def wait_all(self, deadline):
        for role, (process, out) in self.processes.items():
            remaining = max(0.0, deadline - time.time())
            try:
                code = process.wait(timeout=remaining)
            except subprocess.TimeoutExpired:
                process.kill()
                code = process.wait()
                self.records[role]["killed"] = True
            out.close()
            self.records[role]["exit_code"] = code
            self.records[role]["exited_unix"] = time.time()
            print("%s exited role=%s code=%s%s" % (time.strftime("%H:%M:%S"), role, code,
                                                   " (killed)" if self.records[role]["killed"] else ""), flush=True)


def default_timeline(launcher, epoch_file, events):
    server = launcher.launch("server")
    events["server_ready"] = wait_for_line(launcher.log_of("server"), "[Standin.Ready]", server,
                                           scenario.GIVE_UP_SECONDS)
    time.sleep(scenario.WARMUP_SECONDS)
    client1 = launcher.launch("client1")
    events["client1_own"] = wait_for_line(launcher.log_of("client1"), "[Standin.Own]", client1,
                                          scenario.GIVE_UP_SECONDS)
    client2a = launcher.launch("client2a")
    events["client2a_own"] = wait_for_line(launcher.log_of("client2a"), "[Standin.Own]", client2a,
                                           scenario.GIVE_UP_SECONDS)
    epoch = time.time()
    write_atomically(epoch_file, "%.6f\n" % epoch)
    print("%s epoch %.6f written" % (time.strftime("%H:%M:%S"), epoch), flush=True)
    while time.time() < epoch + scenario.seconds_of(scenario.REJOIN_TICK):
        time.sleep(0.002)
    client2b = launcher.launch("client2b")
    events["client2b_own"] = wait_for_line(launcher.log_of("client2b"), "[Standin.Own]", client2b,
                                           scenario.GIVE_UP_SECONDS)
    launcher.wait_all(epoch + scenario.seconds_of(scenario.SERVER_QUIT_TICK) + scenario.GIVE_UP_SECONDS)
    return epoch


def coop_timeline(launcher, epoch_file, events):
    server = launcher.launch("server")
    events["server_ready"] = wait_for_line(launcher.log_of("server"), "[Standin.Ready]", server, coop.GIVE_UP_SECONDS)
    time.sleep(coop.WARMUP_SECONDS)
    for role in coop.CLIENTS:
        process = launcher.launch(role)
        events["%s_own" % role] = wait_for_line(launcher.log_of(role), "[Standin.Own]", process, coop.GIVE_UP_SECONDS)
    epoch = time.time()
    write_atomically(epoch_file, "%.6f\n" % epoch)
    print("%s epoch %.6f written" % (time.strftime("%H:%M:%S"), epoch), flush=True)
    launcher.wait_all(epoch + coop.seconds_of(coop.SERVER_QUIT_TICK) + coop.GIVE_UP_SECONDS)
    return epoch


def terrain_timeline(launcher, epoch_file, events):
    server = launcher.launch("server")
    events["server_ready"] = wait_for_line(launcher.log_of("server"), "[Standin.Ready]", server,
                                           terrain_walk.GIVE_UP_SECONDS)
    time.sleep(terrain_walk.WARMUP_SECONDS)
    client = launcher.launch("client1")
    events["client1_own"] = wait_for_line(launcher.log_of("client1"), "[Standin.Own]", client,
                                          terrain_walk.GIVE_UP_SECONDS)
    epoch = time.time()
    write_atomically(epoch_file, "%.6f\n" % epoch)
    print("%s epoch %.6f written" % (time.strftime("%H:%M:%S"), epoch), flush=True)
    launcher.wait_all(epoch + terrain_walk.seconds_of(terrain_walk.SERVER_QUIT_TICK) + terrain_walk.GIVE_UP_SECONDS)
    return epoch


def duel_timeline(launcher, epoch_file, events, plan):
    server = launcher.launch("server")
    events["server_ready"] = wait_for_line(launcher.log_of("server"), "[Standin.Ready]", server, duel.GIVE_UP_SECONDS)
    time.sleep(duel.WARMUP_SECONDS)
    for role in duel.DUELISTS:
        process = launcher.launch(role)
        events["%s_own" % role] = wait_for_line(launcher.log_of(role), "[Standin.Own]", process, duel.GIVE_UP_SECONDS)
    epoch = time.time()
    write_atomically(epoch_file, "%.6f\n" % epoch)
    print("%s epoch %.6f written" % (time.strftime("%H:%M:%S"), epoch), flush=True)
    while time.time() < epoch + duel.seconds_of(plan.join_tick):
        time.sleep(0.05)
    late = launcher.launch(duel.LATE_CLIENT)
    events["%s_own" % duel.LATE_CLIENT] = wait_for_line(launcher.log_of(duel.LATE_CLIENT), "[Standin.Own]", late,
                                                        duel.GIVE_UP_SECONDS)
    launcher.wait_all(epoch + duel.seconds_of(plan.server_quit_tick) + duel.GIVE_UP_SECONDS)
    return epoch


def host_match_timeline(launcher, epoch_file, events):
    server = launcher.launch("server")
    events["server_ready"] = wait_for_line(launcher.log_of("server"), "[Standin.Ready]", server,
                                           host_match.GIVE_UP_SECONDS)
    time.sleep(host_match.WARMUP_SECONDS)
    epoch = time.time()
    write_atomically(epoch_file, "%.6f\n" % epoch)
    print("%s epoch %.6f written" % (time.strftime("%H:%M:%S"), epoch), flush=True)
    processes = {role: launcher.launch(role) for role in host_match.CLIENTS}
    for role, process in processes.items():
        events["%s_own" % role] = wait_for_line(launcher.log_of(role), "[Standin.Own]", process,
                                                host_match.GIVE_UP_SECONDS)
    launcher.wait_all(epoch + host_match.seconds_of(host_match.SERVER_QUIT_TICK) + host_match.GIVE_UP_SECONDS)
    return epoch


def parse_kill_plane(text):
    try:
        height = float(text)
    except ValueError:
        height = math.nan
    if not math.isfinite(height):
        raise argparse.ArgumentTypeError("%s: not a finite height" % text)
    return height


def parse_grid_k(text):
    if text == "none":
        return None
    try:
        value = int(text)
    except ValueError:
        value = 0
    if not 1 <= value <= 16:
        raise argparse.ArgumentTypeError("%s: not a K in 1..16 or 'none'" % text)
    return value


def parse_address(text):
    parts = text.split(".")
    if len(parts) != 4 or not all(part.isdigit() and int(part) <= 255 for part in parts):
        raise argparse.ArgumentTypeError("%s: not an IPv4 address" % text)
    return text


def parse_anchor(text):
    try:
        values = tuple(float(part) for part in text.split(","))
    except ValueError:
        values = ()
    if len(values) != 3 or not all(math.isfinite(value) for value in values):
        raise argparse.ArgumentTypeError("%s: not three finite numbers X,Y,Z" % text)
    return values


def terrain_extra_args(bad_terrain_seed, provider_delay, anchor=terrain_walk.ORIGIN_ANCHOR, client_anchor=None,
                       anchor_range=None):
    client_seed = terrain_walk.TERRAIN_SEED + (1 if bad_terrain_seed else 0)
    delay = ["--provider-delay", "%g" % provider_delay] if provider_delay else []
    client_anchor = anchor if client_anchor is None else client_anchor
    return {"server": terrain_walk.terrain_args(terrain_walk.TERRAIN_SEED, anchor, anchor, anchor_range) + delay,
            "client1": terrain_walk.terrain_args(client_seed, client_anchor, anchor, anchor_range) + delay}


def coop_extra_args(max_local_players):
    players = ["--max-players", str(coop.MAX_PLAYERS)]
    return {"server": players + ["--max-local-players", str(max_local_players)], "client1": players,
            "client2": players}


def main():
    parser = argparse.ArgumentParser(description="Runs a headless scenario as processes.")
    parser.add_argument("scenario", nargs="?", choices=("default", "coop", "terrain_walk", "duel", "host_match"),
                        default="default",
                        help="default: task 6's leave and rejoin; coop: two local players on client 1; terrain_walk: "
                             "streamed terrain, a walk across chunk edges; duel: two clients fight far from the origin, "
                             "walk away, and a third client joins")
    parser.add_argument("--tag", required=True)
    parser.add_argument("--repo", default=str(Path(__file__).resolve().parents[2]))
    parser.add_argument("--exe", default=None)
    parser.add_argument("--bad-seed", choices=scenario.CLIENTS, default=None)
    parser.add_argument("--max-local-players", type=int, choices=range(1, coop.MAX_LOCAL_PLAYERS + 1),
                        default=coop.MAX_LOCAL_PLAYERS, help="coop: the server's limit per connection")
    parser.add_argument("--provider-delay", type=float, default=None,
                        help="terrain_walk: every peer holds the chunks it requests after its start this many seconds")
    parser.add_argument("--bad-terrain-seed", action="store_true",
                        help="terrain_walk: the client streams the terrain of the seed plus one")
    parser.add_argument("--anchor", type=parse_anchor, default=terrain_walk.ORIGIN_ANCHOR,
                        help="terrain_walk: the sim frame's anchor X,Y,Z on every peer; the spawn centre moves with it")
    parser.add_argument("--client-anchor", type=parse_anchor, default=None,
                        help="terrain_walk: the client's anchor instead, the mismatch control; the handshake refuses it")
    parser.add_argument("--anchor-range", type=float, default=None,
                        help="terrain_walk: the anchor-distance limit, metres, on every peer")
    parser.add_argument("--last-leg-seconds", type=float, default=None,
                        help="terrain_walk: the last +x leg's length, seconds (default %g)" % terrain_walk.seconds_of(
                            terrain_walk.LAST_LEG_TICKS))
    parser.add_argument("--grid-k", type=parse_grid_k, default=duel.GRID_K,
                        help="duel: --grid-k on every peer, 1..16, or 'none' to pass no flag (default %d)" % duel.GRID_K)
    parser.add_argument("--walk-seconds", type=float, default=None,
                        help="duel: the duelists' +x walk, seconds (default %g)" % duel.WALK_SECONDS)
    parser.add_argument("--late-provider-delay", type=float, default=None,
                        help="duel: client 3 alone holds the chunks it requests after its start this many seconds")
    parser.add_argument("--no-combat", action="store_true",
                        help="duel: the duelists' scripts leave out the attacks and the guard")
    parser.add_argument("--server-address", type=parse_address, default="127.0.0.1",
                        help="duel: the address the clients connect to (default 127.0.0.1)")
    parser.add_argument("--bind", type=parse_address, default=None,
                        help="duel: the address every peer binds (default 0.0.0.0, LAN-ready; 127.0.0.1 for an "
                             "executable the firewall has no rule for)")
    parser.add_argument("--kill-plane", type=parse_kill_plane, default=None,
                        help="duel: every peer's ring-out plane, world metres (default og-brawler's, below the terrain)")
    parser.add_argument("--allow-busy", action="store_true",
                        help="run while a game or an editor runs; the busy list goes into run.json")
    args = parser.parse_args()
    if args.scenario != "default" and args.bad_seed is not None:
        print("run.py: --bad-seed is the default scenario's control", file=sys.stderr)
        return 2
    if args.scenario != "terrain_walk" and (args.bad_terrain_seed or args.provider_delay is not None):
        print("run.py: --bad-terrain-seed and --provider-delay are the terrain_walk scenario's controls", file=sys.stderr)
        return 2
    if args.scenario != "terrain_walk" and (args.anchor != terrain_walk.ORIGIN_ANCHOR or args.client_anchor is not None
                                            or args.anchor_range is not None):
        print("run.py: --anchor, --client-anchor and --anchor-range are the terrain_walk scenario's", file=sys.stderr)
        return 2
    if args.scenario != "terrain_walk" and args.last_leg_seconds is not None:
        print("run.py: --last-leg-seconds is the terrain_walk scenario's", file=sys.stderr)
        return 2
    if args.last_leg_seconds is not None:
        try:
            terrain_walk.set_last_leg_seconds(args.last_leg_seconds)
        except ValueError as error:
            print("run.py: --last-leg-seconds %s" % error, file=sys.stderr)
            return 2
    if args.scenario != "duel" and (args.grid_k != duel.GRID_K or args.walk_seconds is not None or args.no_combat
                                    or args.server_address != "127.0.0.1" or args.bind is not None
                                    or args.late_provider_delay is not None or args.kill_plane is not None):
        print("run.py: --grid-k, --walk-seconds, --no-combat, --server-address, --bind, --late-provider-delay and "
              "--kill-plane are the duel scenario's", file=sys.stderr)
        return 2
    if args.late_provider_delay is not None and not (math.isfinite(args.late_provider_delay)
                                                     and args.late_provider_delay > 0.0):
        print("run.py: --late-provider-delay %s: not a positive number" % args.late_provider_delay, file=sys.stderr)
        return 2
    duel_plan = None
    if args.scenario == "duel":
        try:
            duel_plan = duel.Plan(duel.WALK_SECONDS if args.walk_seconds is None else args.walk_seconds,
                                  not args.no_combat)
        except ValueError as error:
            print("run.py: --walk-seconds %s" % error, file=sys.stderr)
            return 2
    if args.scenario == "coop" and args.bad_seed is not None:
        print("run.py: --bad-seed is the default scenario's control", file=sys.stderr)
        return 2
    if args.scenario == "default" and args.max_local_players != coop.MAX_LOCAL_PLAYERS:
        print("run.py: --max-local-players is the coop scenario's control", file=sys.stderr)
        return 2
    plan = {"coop": coop, "terrain_walk": terrain_walk, "duel": duel, "host_match": host_match}.get(args.scenario,
                                                                                                    scenario)
    script_text = duel_plan.script_text if duel_plan is not None else plan.script_text

    repo = Path(args.repo).resolve()
    exe = Path(args.exe).resolve() if args.exe else repo / "target" / "debug" / "standin.exe"
    run_dir = repo / "runs" / args.tag
    if not re.fullmatch(r"[A-Za-z0-9_.-]+", args.tag) or args.tag in (".", ".."):
        print("run.py: --tag uses letters, digits, '_', '-' and '.'", file=sys.stderr)
        return 2
    if run_dir.exists():
        print("run.py: %s exists; every run takes a new tag" % run_dir, file=sys.stderr)
        return 2
    if not exe.is_file():
        print("run.py: %s is not built" % exe, file=sys.stderr)
        return 2

    processes = tasklist()
    busy = busy_processes(processes)
    print("%s host check: %d processes; games or editors running: %s" % (
        time.strftime("%H:%M:%S"), len(processes), ", ".join(busy) if busy else "none"), flush=True)
    if busy and not args.allow_busy:
        print("run.py: a game or an Unreal Editor is running; the scenario is a measurement and waits", file=sys.stderr)
        return 3

    run_dir.mkdir(parents=True)
    (run_dir / "scripts").mkdir()
    for role in plan.ROLES:
        (run_dir / "scripts" / ("%s.txt" % role)).write_text(script_text(role), encoding="utf-8", newline="\n")
    server_port = free_udp_port()
    epoch_file = run_dir / "epoch.txt"
    print("%s server port 127.0.0.1:%d" % (time.strftime("%H:%M:%S"), server_port), flush=True)

    extra_args = None
    if args.scenario == "coop":
        extra_args = coop_extra_args(args.max_local_players)
    elif args.scenario == "host_match":
        extra_args = {"server": list(host_match.SERVER_ARGS)}
    elif args.scenario == "terrain_walk":
        extra_args = terrain_extra_args(args.bad_terrain_seed, args.provider_delay, args.anchor, args.client_anchor,
                                        args.anchor_range)
    if args.scenario == "duel":
        extra_args = {role: duel.peer_args(args.grid_k) + duel_plan.role_args(role) for role in duel.ROLES}
        if args.late_provider_delay is not None:
            extra_args[duel.LATE_CLIENT] += ["--provider-delay", "%g" % args.late_provider_delay]
        if args.kill_plane is not None:
            for role in duel.ROLES:
                extra_args[role] += ["--kill-plane", repr(args.kill_plane)]
        launcher = Launcher(exe, repo, run_dir, args.tag, epoch_file, server_port, None, extra_args,
                            server_address=args.server_address, bind=args.bind or duel.BIND)
    else:
        launcher = Launcher(exe, repo, run_dir, args.tag, epoch_file, server_port, args.bad_seed, extra_args)
    events = {}
    if args.scenario == "duel":
        epoch = duel_timeline(launcher, epoch_file, events, duel_plan)
    elif args.scenario == "coop":
        epoch = coop_timeline(launcher, epoch_file, events)
    elif args.scenario == "terrain_walk":
        epoch = terrain_timeline(launcher, epoch_file, events)
    elif args.scenario == "host_match":
        epoch = host_match_timeline(launcher, epoch_file, events)
    else:
        epoch = default_timeline(launcher, epoch_file, events)

    bound = {}
    for role in plan.ROLES:
        line = find_line(launcher.log_of(role), "[Standin.Ready]")
        match = re.search(r" port=(\d+)", line or "")
        bound[role] = int(match.group(1)) if match else None
    record = {"tag": args.tag, "scenario": args.scenario, "exe": str(exe), "server_port": server_port,
              "bound_ports": bound, "epoch": epoch, "bad_seed": args.bad_seed,
              "host_check": {"processes": len(processes), "busy": busy},
              "waits": {name: line is not None for name, line in events.items()}, "roles": launcher.records}
    if args.scenario == "coop":
        record["max_local_players"] = args.max_local_players
    if args.scenario == "terrain_walk":
        record["terrain_seed"] = terrain_walk.TERRAIN_SEED
        record["bad_terrain_seed"] = args.bad_terrain_seed
        record["provider_delay"] = args.provider_delay
        record["anchor"] = list(args.anchor)
        record["client_anchor"] = list(args.client_anchor) if args.client_anchor is not None else None
        record["anchor_range"] = args.anchor_range
        record["last_leg_seconds"] = terrain_walk.seconds_of(terrain_walk.LAST_LEG_TICKS)
    if args.scenario == "duel":
        record["terrain_seed"] = duel.TERRAIN_SEED
        record["anchor"] = list(duel.ANCHOR)
        record["grid_k"] = args.grid_k
        record["walk_seconds"] = duel.seconds_of(duel_plan.walk_ticks)
        record["combat"] = duel_plan.combat
        record["join_tick"] = duel_plan.join_tick
        record["server_address"] = args.server_address
        record["late_provider_delay"] = args.late_provider_delay
        record["kill_plane"] = args.kill_plane
        record["bind"] = launcher.bind
    record["allow_busy"] = args.allow_busy
    write_atomically(run_dir / "run.json", json.dumps(record, indent=2) + "\n")
    print("%s run.json written; ports %s" % (time.strftime("%H:%M:%S"), bound), flush=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
