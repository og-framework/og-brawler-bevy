# SPDX-License-Identifier: BUSL-1.1
# docs/Scenario-rationale.md

import argparse
import csv
import io
import json
import os
import re
import socket
import subprocess
import sys
import time
from pathlib import Path

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parent))
import scenario  # noqa: E402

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
    def __init__(self, exe, repo, run_dir, tag, epoch_file, server_port, bad_seed):
        self.exe = exe
        self.repo = repo
        self.run_dir = run_dir
        self.tag = tag
        self.epoch_file = epoch_file
        self.server_port = server_port
        self.bad_seed = bad_seed
        self.processes = {}
        self.records = {}

    def launch(self, role):
        script = self.run_dir / "scripts" / ("%s.txt" % role)
        command = [str(self.exe)]
        if role == "server":
            command += ["--server", "--port", str(self.server_port)]
        else:
            command += ["--client", "--connect", "127.0.0.1:%d" % self.server_port, "--headless"]
        command += ["--bind", "127.0.0.1", "--tag", self.tag, "--role", role, "--script", str(script),
                    "--epoch-file", str(self.epoch_file)]
        if role == self.bad_seed:
            command += ["--seed", OTHER_SEED]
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


def main():
    parser = argparse.ArgumentParser(description="Runs the headless scenario as processes.")
    parser.add_argument("--tag", required=True)
    parser.add_argument("--repo", default=str(Path(__file__).resolve().parents[2]))
    parser.add_argument("--exe", default=None)
    parser.add_argument("--bad-seed", choices=scenario.CLIENTS, default=None)
    args = parser.parse_args()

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
    if busy:
        print("run.py: a game or an Unreal Editor is running; the scenario is a measurement and waits", file=sys.stderr)
        return 3

    run_dir.mkdir(parents=True)
    (run_dir / "scripts").mkdir()
    for role in scenario.ROLES:
        (run_dir / "scripts" / ("%s.txt" % role)).write_text(scenario.script_text(role), encoding="utf-8", newline="\n")
    server_port = free_udp_port()
    epoch_file = run_dir / "epoch.txt"
    print("%s server port 127.0.0.1:%d" % (time.strftime("%H:%M:%S"), server_port), flush=True)

    launcher = Launcher(exe, repo, run_dir, args.tag, epoch_file, server_port, args.bad_seed)
    events = {}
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

    bound = {}
    for role in scenario.ROLES:
        line = find_line(launcher.log_of(role), "[Standin.Ready]")
        match = re.search(r" port=(\d+)", line or "")
        bound[role] = int(match.group(1)) if match else None
    record = {"tag": args.tag, "exe": str(exe), "server_port": server_port, "bound_ports": bound, "epoch": epoch,
              "bad_seed": args.bad_seed, "host_check": {"processes": len(processes), "busy": busy},
              "waits": {name: line is not None for name, line in events.items()}, "roles": launcher.records}
    write_atomically(run_dir / "run.json", json.dumps(record, indent=2) + "\n")
    print("%s run.json written; ports %s" % (time.strftime("%H:%M:%S"), bound), flush=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
