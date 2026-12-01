<!-- SPDX-License-Identifier: BUSL-1.1 -->
# The scenario harness — rationale

For `tools/scenario/` (og-brawler-bevy task 6): `scenario.py` (the timeline and the scripts), `run.py` (runs one
scenario as processes), `check.py` (checks a run's logs) and `test_check.py` (its self-test). It is og-sim-session's
headless scenario (`extern/og-sim-session/og-sim-session/tests/HeadlessScenario.h`, rationale
`HeadlessScenario-rationale.md` there) with the brawler instead of the test game, and one process per peer over UDP on
127.0.0.1 instead of one thread per peer. Python 3 standard library only; the scripts write no bytecode.

```
python tools/scenario/run.py --tag <T> [--bad-seed client1|client2a|client2b] [--exe <standin.exe>]
python tools/scenario/check.py runs/<T>
python tools/scenario/test_check.py
```

Run from the repository root after `cargo build -p standin`; `run.py` uses `target/debug/standin.exe` by default.
`runs/` is ignored by git.

<!-- lint-external-ref: t6_badseed -- a run's tag: run.py's output folder runs/t6_badseed, which git ignores and the lint does not index -->
<!-- lint-external-ref: test_the_baseline_counts_a_known_log -- a Python test method in tools/scenario/test_check.py; the lint does not index .py files -->

## 1. The timeline

| Step | `run.py` | og-sim-session's scenario |
|---|---|---|
| 1 | Checks the host (§3), picks a free 127.0.0.1 UDP port, writes the four scripts | — |
| 2 | Starts `server` (`--server --port P`) and waits for its `[Standin.Ready]` line | the authority's thread starts and opens |
| 3 | Waits 2 s | `kAuthorityWarmupSeconds` = 2 |
| 4 | Starts `client1`, waits for its `[Standin.Own]` line (its own brawler registered) | client 1, then wait for `ownRegistered[1]` |
| 5 | Starts `client2a`, waits for its `[Standin.Own]` | client 2, then wait for `ownRegistered[2]` |
| 6 | Writes the epoch file (`runs/<T>/epoch.txt`, the current Unix time): script tick 0 | `scriptStartSeconds` |
| 7 | `client2a` quits at its script tick 240 | `kLeaveTick` = 240 |
| 8 | At tick 300 starts `client2b` (a new process, a new connection, a new sim id) | `kRejoinTick` = 300 |
| 9 | `client1` and `client2b` quit at tick 600; `server` quits at tick 720 | `kScriptTicks` = 600, then the server stops |
| 10 | Waits for every process (30 s past tick 720, then kills it and records `killed`), writes `run.json` | joins the threads |

- Each wait gives up after 30 s (`kGiveUpSeconds` is 20 s in the C++; the processes also spend time starting). A failed
  wait does not stop the run: the next step runs, and the check reports what is missing.
- **The scripts** (`scenario.script_text`): legs of 60 ticks, 50 walking and 10 idle, the directions +x, +z, −x, −z in
  turn, each client starting one direction further (client 1 at +x, 2a at +z, 2b at −x). Walking 50 ticks at 1 m/s is
  0.83 m, so a client returns to its spawn point every 4 legs and stays well inside the 15 m floor. `client2b`'s script
  starts at tick 300. The server's script is `720 quit`.
- **Every process shares the host's wall clock** through the epoch file: a process's script tick is
  `floor((now − epoch) × 60)` (`Standin-rationale.md` §2).
- **`--bad-seed <role>`** gives that client the seed `a5…a5` instead of `5a…5a`; its world identity differs, so the
  server refuses its handshake. That is the scenario's seen-failing case (§5).

## 2. `run.json` and the run folder

`runs/<T>/` holds `<role>.log` (the stand-in's log), `<role>.out.txt` (its standard output and error), `scripts/`,
`epoch.txt`, `run.json` and, after `check.py`, `baseline.json`. `run.json` records the tag, the executable, the server
port, each role's bound port (from its `[Standin.Ready]` line), the epoch, the bad-seed role, the host check, which waits
succeeded, and per role the command line, pid, launch and exit times, exit code and whether it was killed.

## 3. Ports and the host

- **Port:** `run.py` binds a UDP socket to 127.0.0.1:0, takes the port the OS chose, closes it, and uses it only if
  `netstat -ano -p UDP` does not list it; clients bind their own ephemeral ports. Every process binds 127.0.0.1 only.
- **The host check:** the runs are measurements, so `run.py` lists the processes (`tasklist`) and refuses (exit 3,
  nothing launched, no run folder) while a game or an Unreal Editor runs: names matching `wow*`, `overwatch*`,
  `diablo*`, `d4*`, `hearthstone*`, `sc2*`, `starcraft*`, `heroesofthestorm*`, `cod*`, `unrealeditor*` or
  `ue4editor*`. The launcher `Battle.net.exe` is not a game. The check's result is printed and kept in `run.json`.

## 4. The checks (`check.py`)

`check.py runs/<T>` prints `PASS` or `FAIL` per check with its evidence, then `CHECK PASSED` (exit 0) or `CHECK FAILED`
(exit 1). There are 15 checks:

| Check | Passes when |
|---|---|
| `exit-codes` | all four roles exited 0 (`run.json`) |
| `no-og-check-failed` | no log and no `.out.txt` contains `OG_CHECK failed` |
| `startup-tags:<role>` (4) | between the plugin's `[OgBevy.Peer] opened` and `[OgBevy.Peer] session started` lines, the tags of og-sim-session's `kStartupTags` occur exactly once each, in its order: `[SimHost.Mode]`, `[SimNet.Host]`, `[LatencyKnobs]`, `[ClockSource.Config]`, `[SimHost.Backend]`, `[SimHost.Frame]` (a `[Warning]` or `[Error]` prefix is skipped, as the C++ `tagOf` does) |
| `own-local:<client>` (3) | the client's own sim id (its `[Standin.Ready]` line) is non-zero and was spawned `local=1 local_index=0`; every other brawler it spawned is `local=0 local_index=none` |
| `roster:<client>` (3) | the client registered every brawler the server held during the client's session (from its `[Standin.Ready]` line + 1 s to its quit − 1 s), and no sim id the server never had |
| `leave-rejoin:server`, `leave-rejoin:client1` | the leaver (client 2a's own id) was first despawned no earlier than tick 240, and the rejoiner (client 2b's own id, a different id) was last spawned no earlier than tick 300, each within 0.1 s of slack. The rejoiner's last spawn, not its first, is read so that a reused id fails on the different-id clause alone: its first spawn would be the leaver's, which fails the tick bound anyway and hides the clause |
| `server-counters` | the server's stop line reads `result=ok`, `refusals=0`, `joined=3` and `left=3` |

- **"The brawlers the roster names"** is read from the authority, whose registrations are the roster: the server's
  spawn and despawn times give each sim id's life, and a client must hold every id alive through its own window. The
  1 s margins leave time for a join or a leave to reach a client; the scenario's events are seconds apart.
- **The start-up window** is the one start call that succeeded: the plugin logs `opened` after `open` and `session
  started` right after the `start_session` that returned `Ok`, and og-brawler's sink drains the C++ lines of that call
  before it returns (`OgbCrates-rationale.md` §5).

## 5. The seen-failing cases

- **The AC's own:** `run.py --bad-seed client2b`. The server refuses client 2b's handshake (a different world identity
  is a different og-net `buildIdentity`); the client logs `[OGNet.Conn] down … reason=Rejected reject=BuildMismatch`,
  its link goes `Disconnected`, and it exits 6 before its session starts. `check.py` fails exactly `exit-codes`,
  `startup-tags:client2b`, `own-local:client2b`, `roster:client2b`, both `leave-rejoin` checks (no rejoiner id) and
  `server-counters` (`joined=2`): 8 of 15 pass (run `t6_badseed`, 2026-11-30).
- **Every check's own:** `test_check.py` builds a synthetic passing run (four logs in the stand-in's format, `run.json`),
  asserts that it passes all 15 checks, then applies 20 poisons, **one per documented clause** of each check, each on a
  fresh copy. Each poison names the checks it must fail, and the test asserts that **exactly** those fail and that the
  clean copy passed just before. Every one of the 15 checks is named by at least one poison (asserted). The poisons:

  | Check | Poisons (one per clause) |
  |---|---|
  | `exit-codes` | client 2b's exit code 3 |
  | `no-og-check-failed` | `OG_CHECK failed` in client 1's `.out.txt`; in client 2a's `.log` |
  | `startup-tags:*` | a tag missing (client 2a); a tag misspelt (server); two tags swapped (client 1, the order); one tag twice (client 2b, once each) |
  | `own-local:*` | client 1's own brawler spawned remote; client 1's own brawler at `local=1 local_index=1`; client 2a's own brawler with `local_index=none`; a remote brawler spawned local (client 2b) |
  | `roster:*` | a remote spawn missing on client 2a; on client 2b; an id the server never had (9) on client 1 |
  | `leave-rejoin:*` | the leaver despawned 1 s before tick 240 (server); the rejoiner spawned 1 s before tick 300 (client 1); client 2b's own id = 2, the leaver's, in a run where the server reuses id 2 (fails both `leave-rejoin` checks, on the different-id clause alone) |
  | `server-counters` | `refusals=1`; `result=StopFailed`; `left=2` |

- **The clause mutants** (og-brawler-bevy task 6 review, rework 1): nine copies of `check.py`, each with one clause
  deleted (unknown ids ignored, the others-remote rule dropped, `leaver != rejoiner` dropped, the tags compared as a set,
  `result=ok` ignored, the `.log` half of the `OG_CHECK` search dropped, `left` ignored, the own local index ignored,
  duplicate tags folded), each make `test_check.py` fail, and only on the poisons of that clause (the set comparison on
  both the swap and the duplicate, the local-index one on both index poisons).

## 6. The baseline (not gated)

`check.py` also writes `baseline.json` and prints, per client, the resims and corrections per minute. Task 12 compares
streaming against these flat-floor numbers.

- **Duration:** from the client's `[OgBevy.Peer] session started` line to its `[OgBevy.Peer] stopped` line.
- **Resims requested:** the sum of `requested=` over the client's `[ResimProbe.Gate]` lines (og-simulation
  `SimulationManager.h`, one line per window of 120 divergence checks, about 2 s at 60 Hz). **Resims finished:** the sum
  of `finishes=` over `[ResimProbe.Apply]`. A window still open when the session stops is not printed, so up to 2 s of
  the end is not counted.
- **Corrections:** the sum of `corrections=` over the client's `[DivergenceProbe.Window]` lines, both classes
  (`LocallyPredicted` and `RemoteProxy`), og-simulation `NetSyncTelemetry.h`. It counts every authority correction the
  client compared with its prediction, about 30 per second per class in these runs, so it follows the number of
  brawlers, not their errors. **Disagreed** is the sum of `disagreed=`: the corrections whose state disagreed with the
  prediction, the misprediction rate. A class with no correction in a window prints no line.
- **Short sessions:** a client's session in the scenario is 4 to 10 s, two to five Gate windows, so one window's
  requests move a per-minute figure by 6 to 15. Task 12 compares like with like (the same scenario, interleaved).
- **Per minute** = the sum ÷ the duration in minutes, to two decimals.
- `test_check.py`'s `test_the_baseline_counts_a_known_log` is the known figure: a log with one Gate window
  (`requested=2`), one Apply window (`finishes=2`) and two correction windows (`7` + `3`, `disagreed` `1` + `0`) over
  17.48 s gives exactly those sums and `round(sum ÷ 17.48 × 60, 2)` per minute.
