<!-- SPDX-License-Identifier: BUSL-1.1 -->
# The scenario harness — rationale

For `tools/scenario/` (og-brawler-bevy task 6; the `coop` scenario, task 55): `scenario.py` (the timeline and the
scripts), `run.py` (runs one scenario as processes), `check.py` (checks a run's logs) and `test_check.py` (its
self-test); for `coop`, `coop.py`, `coop_check.py` and `test_coop_check.py` (§7); for `terrain_walk`, `terrain_walk.py`,
`terrain_check.py` and `test_terrain_check.py` (§8); for `duel`, `duel.py`, `duel_check.py` and `test_duel_check.py`
(§9, task 20); for the gameplay events, `events_check.py`, `test_events_check.py` and the `host_match` scenario,
`host_match.py` (§10, task 29). It is og-sim-session's
headless scenario (`extern/og-sim-session/og-sim-session/tests/HeadlessScenario.h`, rationale
`HeadlessScenario-rationale.md` there) with the brawler instead of the test game, and one process per peer over UDP on
127.0.0.1 instead of one thread per peer. Python 3 standard library only; the scripts write no bytecode.

```
python tools/scenario/run.py [default] --tag <T> [--bad-seed client1|client2a|client2b] [--exe <standin.exe>]
python tools/scenario/check.py [default] runs/<T>
python tools/scenario/test_check.py
python tools/scenario/run.py coop --tag <T> [--max-local-players 1..4] [--exe <standin.exe>]
python tools/scenario/check.py coop runs/<T>
python tools/scenario/test_coop_check.py
```

Run from the repository root after `cargo build -p standin`; `run.py` uses `target/debug/standin.exe` by default.
`runs/` is ignored by git.

<!-- lint-external-ref: t6_badseed -- a run's tag: run.py's output folder runs/t6_badseed, which git ignores and the lint does not index -->
<!-- lint-external-ref: test_the_baseline_counts_a_known_log -- a Python test method in tools/scenario/test_check.py; the lint does not index .py files -->
<!-- lint-external-ref: test_the_phase_figures_count_a_known_log -- a Python test method in tools/scenario/test_coop_check.py; the lint does not index .py files -->
<!-- lint-external-ref: test_the_coop_scripts_are_the_timeline -- a Python test method in tools/scenario/test_coop_check.py; the lint does not index .py files -->
<!-- lint-external-ref: t55_maxlocal1 -- a run's tag: run.py's output folder runs/t55_maxlocal1, which git ignores and the lint does not index -->
<!-- lint-external-ref: terrain_walk -- the scenario name run.py and check.py take, and the module tools/scenario/terrain_walk.py; the lint does not index .py files -->
<!-- lint-external-ref: client_anchor -- a key of run.json, written by tools/scenario/run.py; the lint does not index .py files -->
<!-- lint-external-ref: last_leg_seconds -- a key of run.json, written by tools/scenario/run.py; the lint does not index .py files -->
<!-- lint-external-ref: host_match -- the scenario name run.py takes, and the module tools/scenario/host_match.py; the lint does not index .py files -->
<!-- lint-external-ref: one_record_per_state -- a check name events_check.py prints, in tools/scenario/events_check.py; the lint does not index .py files -->
<!-- lint-external-ref: confirmed_by_server -- a check name events_check.py prints, in tools/scenario/events_check.py; the lint does not index .py files -->
<!-- lint-external-ref: unconfirmed_flagged -- a check name events_check.py prints, in tools/scenario/events_check.py; the lint does not index .py files -->
<!-- lint-external-ref: relogged_once -- a check name events_check.py prints, in tools/scenario/events_check.py; the lint does not index .py files -->
<!-- lint-external-ref: t11_run1 -- a run's tag: run.py's output folder runs/t11_run1, which git ignores and the lint does not index -->
<!-- lint-external-ref: t11_run3 -- a run's tag: run.py's output folder runs/t11_run3, which git ignores and the lint does not index -->
<!-- lint-external-ref: t20_final1 -- a run's tag: run.py's output folder runs/t20_final1, which git ignores and the lint does not index -->
<!-- lint-external-ref: t20_final3 -- a run's tag: run.py's output folder runs/t20_final3, which git ignores and the lint does not index -->
<!-- lint-external-ref: t20_ref1 -- a run's tag: run.py's output folder runs/t20_ref1, which git ignores and the lint does not index -->
<!-- lint-external-ref: t20_cand1 -- a run's tag: run.py's output folder runs/t20_cand1, which git ignores and the lint does not index -->
<!-- lint-external-ref: t20_ref2 -- a run's tag: run.py's output folder runs/t20_ref2, which git ignores and the lint does not index -->
<!-- lint-external-ref: g21_duel_far_1 -- a run's tag: gate 21's kept run, in the initiative's gate folder outside this tree -->
<!-- lint-external-ref: g21_duel_far_noshots_2 -- a run's tag: gate 21's kept run, in the initiative's gate folder outside this tree -->
<!-- lint-external-ref: rv21_duel_far_1 -- a run's tag: gate 21's review run, in the initiative's gate folder outside this tree -->
<!-- lint-external-ref: late_provider_delay -- a key of run.json, written by tools/scenario/run.py; the lint does not index .py files -->
<!-- lint-external-ref: walk_seconds -- a key of run.json, written by tools/scenario/run.py; the lint does not index .py files -->
<!-- lint-external-ref: join_tick -- a key of run.json, written by tools/scenario/run.py; the lint does not index .py files -->
<!-- lint-external-ref: server_address -- a key of run.json, written by tools/scenario/run.py; the lint does not index .py files -->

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
`epoch.txt`, `run.json` and, after `check.py`, `baseline.json`. `run.json` records the tag, the scenario (task 55;
`check.py` refuses, exit 2, to check a run of the other scenario; a run without the field is `default`), the executable,
the server
port, each role's bound port (from its `[Standin.Ready]` line), the epoch, the bad-seed role, the host check, which waits
succeeded, and per role the command line, pid, launch and exit times, exit code and whether it was killed.

## 3. Ports and the host

- **Port:** `run.py` binds a UDP socket to 127.0.0.1:0, takes the port the OS chose, closes it, and uses it only if
  `netstat -ano -p UDP` does not list it; clients bind their own ephemeral ports. Every process binds 127.0.0.1 only,
  except in the `duel` scenario, which binds 0.0.0.0 (§9).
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

## 7. The `coop` scenario (task 55)

Design §6.6 and §7: two local players on one client, a drop-in and a drop-out, seen by a second client. `coop.py` holds
the timeline and the scripts, `coop_check.py` the checks, `test_coop_check.py` their self-test. It reuses `run.py`'s
launcher and `check.py`'s log reader and generic checks.

**The timeline** (`run.py coop`):

| Step | What happens |
|---|---|
| 1 | The host check and the port, as §1 and §3; three scripts |
| 2 | `server` starts with `--max-players 8 --max-local-players 4` (or the `--max-local-players` given to `run.py`); wait for its `[Standin.Ready]`, then 2 s |
| 3 | `client1`, then `client2`, each with `--max-players 8`; wait for each one's `[Standin.Own]` |
| 4 | The epoch file: script tick 0 |
| 5 | Client 1's player 0 walks from tick 0; at tick 120 client 1 asks for a second local player (`join_local`); player 1 walks from tick 140; at tick 360 client 1 removes it (`leave_local`) |
| 6 | Both clients quit at tick 600, the server at 720; `run.json` with `"scenario": "coop"` |

- **`--max-players` goes to the clients too:** a client's own `max_players` is used only in its session-full notice
  (task 54's A3), so the clients get the server's value, and a notice would name the server's limit.
- **The scripts:** player 0 walks legs along x only (60 ticks, 50 walking and 10 idle), toward −x first; player 1
  walks three legs along z, from ticks 140, 200 and 260, then stands until the leave. og-brawler's seat policy places
  player 1 1.5 m toward +x of player 0, so the two never close on each other, and each axis is one player's: a leg's
  motion along the other axis is the other player's input. Client 2 stands (`0 idle`) and watches.
- **The server logs its poses** (`[Standin.Pose]`, every 5 ticks; `Standin-rationale.md` §3), so the check can see
  each character move as its own script says.

**The checks** (`check.py coop runs/<T>`): 19.

| Check | Passes when |
|---|---|
| `exit-codes` | `run.json` names the `coop` scenario and all three processes exited 0 |
| `no-og-check-failed` | as §4 |
| `startup-tags:<role>` (3) | as §4 |
| `own-local:<client>` (2) | the client's own sim id was spawned `local=1 local_index=0`; every other brawler but client 1's joiner was spawned remote |
| `roster:<client>` (2) | as §4, the joiner among the server's ids |
| `coop-requests:client1` | one join request for index 1 within 6 ticks of tick 120 and one leave request within 6 ticks of tick 360, and no other request; index 1's states include `Requested`, `Live`, `Leaving`, `Absent` in that order and end `Absent`; no refusal (no `[OgbCapi.LocalPlayer] refused` line, every state line `refusal=none`) |
| `coop-add:client1` | exactly one brawler was spawned `local=1 local_index=1` (the joiner), no earlier than tick 114 and before tick 360, and it is the sim id of every `Live` line of index 1 |
| `coop-add:client2` | client 2 spawned the joiner `local=0 local_index=none`, in the same tick bounds |
| `coop-seat:server` | the server granted one seat beyond index 0, at index 1, to the joiner's id, between ticks 114 and 360, and vacated the same seat no earlier than tick 354 |
| `coop-remove:<role>` (3) | the role despawned the joiner (the server: the id its seat named) between ticks 354 and 480 |
| `coop-inputs:server` | between ticks 130 and 350 the server collected at least 198 remote inputs (90 % of 220 ticks) from each of client 1's characters' queues (`[CollectInput] id=<N> … source=RemoteQueue`) |
| `coop-moves:server` | every walking leg of either character that lies inside ticks 130 to 350 moved that character at least 0.5 m along its direction and at most 0.25 m across it, on the server, between the poses 15 ticks after the leg's start and 15 ticks after its end |
| `server-counters` | `result=ok`, `refusals=0`, `joined=2`, `left=2` |

- **"Both characters' scripted inputs applied between ticks 130 and 350"** is two checks: `coop-inputs` (the server
  took each character's input from its own queue on at least 90 % of the ticks) and `coop-moves` (what it applied was
  the script's: each character walked its own axis). A walking leg is 50 ticks at 1 m/s, 0.83 m; the server measured
  0.77 to 0.79 m and 0 m across. The 15-tick lag covers the input delay, 6 ticks here (`releaseTick` − `captureTick` in the server's `[Release]` lines), and the presentation.
- **The joiner's id** comes from client 1's spawn line with `local_index=1`; the server's checks read the id its seat
  grant names and require it to be the same. An ambiguous joiner (two such spawns) fails every check that uses it.
- **Not observable here: the order of the C ABI's client wiring** (task 54's review, mutants M2 and M3; connection
  events and refusals before the roster listing in `serviceClientFrame`). The order matters only when a `Connected`
  event, a refusal and a roster change for the same index meet in one frame. In v0 none can:
  - the client never reconnects, and og-net raises no second `Connected`, so `onConnected` never finds a wanted,
    `Absent` index;
  - a refused request never also gets a roster entry;
  - the one crossing the design names, a leave crossing a server-side removal (§6.11, `NotSeated`), needs a removal
    the client did not ask for, which this scenario does not make.

  A reconnect task should pin both mutants.

**The seen-failing cases:**
- **The AC's own:** `run.py coop --max-local-players 1`. The server's desk refuses index 1 with `IndexOutOfRange`, and
  client 1 logs `[OgbCapi.LocalPlayer] refused op=Join index=1 reason=IndexOutOfRange`; index 1 goes `Requested` then
  `Absent` with that refusal, and its `leave_local` is refused on the client (`NoLocalPlayer`). Run `t55_maxlocal1`:
  `check.py coop` fails exactly the nine checks that need the Add (`coop-requests:client1`, both `coop-add`,
  `coop-seat:server`, the three `coop-remove`, `coop-inputs:server`, `coop-moves:server`); 10 of 19 pass.
- **Every check's own:** `test_coop_check.py` writes a synthetic passing run (three logs, `run.json`), asserts that it
  passes all 19 checks, then applies 42 poisons, **one per clause** of each check, each on a fresh copy, and asserts
  that exactly the checks each poison names fail; every one of the 19 checks is named by at least one poison
  (asserted). Among them: a default run's `run.json`; the join request at tick 200; the leave at tick 300; index 1
  never `Leaving`; index 1 `Requested` again after its last `Absent`; a second join request (index 2); a refusal line;
  the joiner spawned before the join; index 1 `Live` with another sim id; client 2 seeing the joiner only after the
  leave, local, `local=1` with no index, or `local=0` with index 1 (one poison per field of the remote listing); no
  vacated seat; a vacate of another id than the grant's; the seat at index 2; a seat granted before the join; the
  server seating another id than client 1's joiner (fails the four server checks that use it); the joiner despawned at
  tick 500, never, or before the leave; half the joiner's inputs missing; the primary's inputs from another source
  than its queue (`source=Hold`); the primary's inputs missing between ticks 130 and 350 only; the joiner walking along
  x; the joiner walking diagonally (as far along its axis as across it); the primary's poses missing; and the
  start-up, exit-code, `OG_CHECK`, own-local, roster and counter poisons of §5.
- **The clause mutants** (task 55's review, rework 1): 20 copies of `coop_check.py`, each with one clause deleted, make
  `test_coop_check.py` fail, except one that no longer applies: `coop-moves`' "both characters were measured" clause was
  always true (each window leg is listed for both ids, measured or not) and was deleted; a missing pose already fails
  that leg.
- `test_the_coop_scripts_are_the_timeline` checks the scripts against the timeline; the stand-in's own tests parse the
  command forms (`Standin-rationale.md` §2).

**The baseline (not gated).** `check.py coop` writes `baseline.json` and prints:
- each client's whole-session figures, as §6;
- **client 1's co-op and solo windows:** each probe window is 120 ticks and ends at its line. A window is a co-op
  window when at least 75 % of it lies between ticks 120 and 360, and a solo window when none of it does. Each figure
  is summed over its own line's windows and divided by their total length. This compares two local players with one in
  the same run and process;
- how many listings differed from a spawn's tags (`[OgBevy.Brawler] listed`, `BevyOgBrawler-rationale.md` §9).

`test_the_phase_figures_count_a_known_log` is the known figure: four Gate windows (ticks 110, 230, 350, 470) and four
Divergence windows (118, 238, 358, 478); co-op takes 230 and 350 (and 238, 358), solo takes 110 (and 118).

## 8. The `terrain_walk` scenario (task 11)

```
python tools/scenario/run.py terrain_walk --tag <T> [--bad-terrain-seed] [--provider-delay <S>] [--anchor <X,Y,Z>]
       [--client-anchor <X,Y,Z>] [--anchor-range <M>] [--last-leg-seconds <S>] [--allow-busy] [--exe <standin.exe>]
python tools/scenario/check.py terrain_walk runs/<T>
python tools/scenario/test_terrain_check.py
```

- **Peers:** the server and one headless client, both with `--terrain-seed 7 --spawn-centre 55,58 --spawn-clearance 3.06`,
  so the client's brawler spawns at (58, 58) 2 m above its rest height of 1.06 m and drops. `--bad-terrain-seed` gives the
  client seed 8.
- **The anchor (task 13).** `--anchor X,Y,Z` passes `--anchor` to every peer and moves the spawn centre with it (A.x + 55,
  A.z + 58); SeededTerrain is sampled at those world coordinates. `--client-anchor` gives the client another anchor, the
  handshake's control (the client is refused with `BuildMismatch`, exit 6, and its `[Anchor]` line differs from the
  server's). `--anchor-range` passes `--anchor-range`. `run.json` records `anchor`, `client_anchor` and `anchor_range`.
  `check.py` is unchanged: the trace, the provider's heights and the lattice origin are world values at any anchor, and
  the 16 checks pass at the test anchor (29952, 0, 29952), three runs of three, as at 0 (task 13's notes).
- **The script** (`terrain_walk.py`): stand 300 ticks; walk +x 600 ticks across x = 64; walk +z 600 ticks across z = 64;
  walk diagonally (−0.7071, −0.7071) 900 ticks through the corner (64, 64); walk +x 5400 ticks across x = 64 and x = 128;
  stand 300 ticks; quit at 8100. The server quits 120 ticks later.
- **`--last-leg-seconds S`** (task 77b) sets the last +x leg to S seconds (default 90, 5400 ticks); the walk's end, the
  client's quit and the server's quit move with it. S must be a positive whole number of 60 Hz ticks, and the option is
  refused for the other scenarios (exit 2). `run.json` records `last_leg_seconds`. With 660 the brawler walks from about
  x = 60 to 720 m, past the toroidal images (7..9, 0) of the spawn ring's cells, the roaming run of task 77b's B7. The walk speed is 1 m/s; og-brawler's input has no dash
  (`OgbWorld-rationale.md` §11), so no leg dashes.
- **`--allow-busy`** runs the scenario while a game or an editor runs (a headless run is allowed then); `run.json` records
  the busy list either way.

**The checks** (`terrain_check.py`; one row per check, every clause seen failing in `test_terrain_check.py`, 35 poisons;
its synthetic run walks a stretch with slope 0.3, so the rest height's slope term is pinned):

| Check | Passes when |
|---|---|
| `exit-codes` | both processes exit 0 |
| `no-og-check-failed` | no `OG_CHECK failed` in a log or an output |
| `guard` | both peers log the same `[StaticStream.Guard]` line, and its G equals the guard formula over the line's own inputs (vMax · tickSeconds · (window + lead + margin + 2 · (lead + inputDelay)) + bodyRadius) within 2 mm |
| `horizon` | the client logged `[Terrain.Horizon]` windows, and in none is the measured lead or input delay above the configured one |
| `chunk-hashes` | at least one coordinate is added on both peers, and every coordinate added on both has one hash |
| `streamed` | each peer adds a chunk after its start set (tick above 0) |
| `rule-r-inserts` | no `[Terrain.Chunk] op=add` after the start has a counted body within G (the formula's) of the chunk |
| `late`, `slot-collisions` | no `[Terrain.Late]`, no `[Terrain.SlotCollision]` on either peer |
| `chunk-slots` | every coordinate added on the peers has one slot across both peers' `[Terrain.Chunk] op=add` lines, and both `[Terrain.World]` lines end with the same `reserved=` (absent on both passes, for a pre-77b log) (task 77b) |
| `client-settles` | the client's own brawler is within 1 m of its spawn (the server's first sample) within 600 trace samples. Before task 76d the samples before that were its pre-correction placeholder at the origin. Since 76d the client starts the brawler at the authority's position (`OgbWorld-rationale.md` §13), so the first sample is already there: a 76d run reports "after 0 trace samples". check.py's message still calls that sample "the pre-correction pose" |
| `no-fall-through:<role>` | every sample has a surface under it, the root (the capsule centre) is never below the surface − 1 cm, and the capsule's bottom (centre − 0.96 m) is never below it either |
| `drop` | the server's first samples start at least 1.5 m above the rest height and land (30 samples in a row within 2 cm of it) within 180 ticks |
| `grounded-height:<role>` | from 60 samples after the landing, the height above the surface stays within 1 cm of the rest height, 1.06 m + 0.42 · (√(1 + slope²) − 1) for the triangle's slope |
| `crossings` | the server's samples of the brawler change chunk at least 3 times, with at least one corner: both coordinates in one sample, or an x and a z change within 60 ticks |

Since task 77b there are 17 checks; the clean shipped run passes 17 of 17, with 22 coordinates on both peers, each in
one slot, and `reserved=8` on both (the stand-in's ring, slots 64..71 of 72). A client line given another slot for (2, 0),
or `reserved=9`, fails `chunk-slots` alone.

**Measured** (three runs, `t11_run1`–`t11_run3`, before task 77b): 16 of 16 checks each; 22 coordinates on both peers, equal hashes;
14 chunks streamed after the start set on each peer; 5 or 6 chunk changes and 1 corner; the drop 1.995–1.997 m, landing in
39–40 ticks; no capsule bottom closer than 6.48 cm to the surface; grounded error at most 2.8 mm; the lead 4 ticks (5 in one
window of run 3), the input delay 6.

**Seen failing** (scratch builds; the task's notes give the runs):
- A client with terrain seed 8 is refused at the handshake (`reject=BuildMismatch`, exit 6).
- With og-net's build identity left empty (the identity check bypassed), the same client is admitted and `chunk-hashes`
  fails on all 22 shared coordinates. Its own trace, judged against its seed's surface, also fails `no-fall-through`.
  Leaving out only the world identity is not enough: the spawn points stand at `height_at` + clearance, so they differ
  with the seed, and the config identity alone still refused the client.
- **The guard distance G (the AC's control): only G differs, and the provider is late.** With `--provider-delay 97`,
  every peer holds the chunks it requests after its start 97 s, so chunk (2, 0), wanted about 2 s after the start, arrives
  while the brawler's long +x leg is between 100.6 m and 128 m, within G = 27.36 m of it. R_load (118.66 m) is unchanged in
  both builds:
  - the real policy logs `[Terrain.Late]` for (2, 0) and (2, 1) on both peers when the brawler comes within G (nearest
    27.35 m), holds them out, and inserts them later at 27.5 m; `rule-r-inserts` passes, while `late`, both
    `no-fall-through` and both `grounded-height` fail, since the brawler walks onto the missing ground and falls;
  - a scratch build with G = 1 mm (R_load, R_evict and the target radius kept) inserts them with the brawler 13.7–15.4 m
    away on both peers: `rule-r-inserts` fails (with `guard`), and nothing is late.
  A delay of a few seconds is not enough here: R_load − G is 91 m of walking at 1 m/s.
- A policy with G = 1 mm and the real R_load is caught by `guard` alone when the provider is prompt: R_load = G + the
  chunk's diagonal loads every chunk about 90 m ahead, so G never decides an insert.
- **Missing terrain is caught** (not a G control): G = 1 mm with no lookahead (R_load = G + 1 mm) streams nothing after
  the start set; the brawler walks off the targets' chunks at tick 6776 and falls 46 m, and `guard`, `streamed`, `late`,
  both `no-fall-through` and both `grounded-height` fail.

## 9. The `duel` scenario (task 20)

```
python tools/scenario/run.py duel --tag <T> [--grid-k <1..16>|none] [--walk-seconds <S>] [--no-combat]
       [--server-address <A>] [--bind <A>] [--late-provider-delay <S>] [--allow-busy] [--exe <standin.exe>]
python tools/scenario/check.py duel runs/<T>
python tools/scenario/test_duel_check.py
```

Two headless clients fight far from the origin, walk away together, and a third client joins late. It is the first
scenario with more than one client on streamed terrain, and the first with combat.

- **Peers:** `server`, the duelists `client1` and `client2`, and the late `client3`. Every peer gets `--terrain-seed 7
  --spawn-centre <A.x + 55>,<A.z + 58> --spawn-clearance 3.06 --anchor 29952,0,29952 --grid-k 16` (`duel.peer_args`).
  So the duelists spawn at ring slots 0 and 1, (58, 58) and (57.12, 60.12) in the sim frame (2.29 m apart), and the
  late client at slot 2, (55, 61). Each drops 2 m to its rest height, as in §8. In a combat run `client3` also gets
  `--devices`, for its held projectile (below).
- **The anchor.** The Backlog names (30 000, 0, 30 000). It is not on the 64 m chunk grid (30 000 / 64 = 468.75), and
  `WorldManifest::validate` refuses it: the stand-in exits 4 with `OGB_BAD_ANCHOR` (16) in `[Standin.Exit]` (task 20's
  notes). The scenario uses task 13's test anchor (29 952, 0, 29 952) instead, 468 chunks out, where terrain_walk
  already passes (§8).
- **The address (LAN-ready).** By default every peer binds 0.0.0.0, and the clients connect to `--server-address`
  (default 127.0.0.1). A client on another machine passes the server's LAN address. A 0.0.0.0 bind is subject to the
  host's firewall: the first one by an executable can raise Windows Firewall's prompt, and a cancelled prompt leaves an
  inbound Block rule. Loopback traffic passes either way, so the scenario runs; a LAN peer needs the executable allowed.
  `--bind 127.0.0.1` keeps every peer on loopback, for an executable at another path (a REF build, a mutant copy) that
  has no rule.
- **The slot grid, K = 16 (task 77, RQ-2).** The late client spawns on the ring while the duelists' ground is held
  250–300 m away along +x. Its newcomer cells meet the duelists' held cells in one toroidal slot at K = 8: walking 250 m
  collides with joiner slots 3–5, and 300 m with every joiner slot. At K = 16, none collides up to 600 m. The moving
  body–body figure at K = 16 starts at 658.7 m, above the 600 m bound. The ring's own cells are reserved slots (task
  77b), so only the body–body class remains. With K = 16 and 8 reserved cells, every `[Terrain.World]` line reads `K=16
  slots=264 … reserved=8`. K is in the world identity, so every peer passes the same one.
- **The script** (`duel.Plan`; the ticks are the epoch's, §1):

  | Tick | `client1` (slot 0) | `client2` (slot 1) | What the logs show |
  |---|---|---|---|
  | 0 | stands | stands | the drop |
  | 240 | attacks right toward client 2, for 10 ticks | | client 2's `HitFlinch` |
  | 360–480 | | guards toward client 1 | |
  | 380 | attacks left toward client 2, for 10 ticks | | client 1's `GuardFlinch` (guard blocked) |
  | 540 | | attacks right toward client 1, for 10 ticks | client 1's `HitFlinch` |
  | 660 | attacks left toward client 2, for 10 ticks | | client 2's `HitFlinch` |
  | 780 | walks +x | walks +x | 265 s at 1 m/s (15 900 ticks; `--walk-seconds`) |
  | 16 680 | stands | stands | |
  | 16 740 | | | `run.py` starts `client3` |
  | 16 860 | | | `client3` connects its synthetic pad 0 |
  | 17 340 | | | `client3` holds the right attack with the left stick back and the right stick forward, for 10 ticks: the server's `Idle -> Attacking (Hadouken, projectile spawn requested)` for client 3's sim id, then its `[Projectile.lifetime]` |
  | 18 540 | quits | quits | `client3` quits too; the server quits at 18 660 |

  `attack` and `guard` are the stand-in's script commands (`Standin-rationale.md` §2). The aim is the unit direction
  between the two ring slots, (−0.3827, 0.9239) from slot 0 to slot 1. Standing still, either button starts og-brawler's
  forward swing (sequence 4; `dAttackDirection::classify` in `DAttackDirectionClassifier.h`).
- **The held projectile** (og-brawler-feature-separation task A21). og-brawler starts it when the right attack is held
  with the move direction at the back step of the aim (`wantsHeldProjectile`). The script's `attack right` is neutral
  movement (`Standin-rationale.md` §2), so a script cannot hold the stick back while it attacks; a pad can. The late
  client is the one that throws: under `--devices`, local player 0 follows its devices only (`Standin-rationale.md`
  §10), and `client3` only stands, so it loses no scripted input. Its script connects pad 0 120 ticks after its start
  and, 600 ticks after its start, sets the right stick up, the left stick down and `RightTrigger2` (the right attack)
  down; 10 ticks later it releases all three. On both sticks, up is the camera's forward and down its back
  (`OgbControls-rationale.md` §2, and its §5 table), so the move is the aim's back step whatever the camera. 10 ticks is
  shorter than the Hadouken's commitment, so the hold throws one projectile, not a repeat. The brawler stands 250 m or
  more from the duelists, so the projectile reaches no one. **A real gamepad on the host** takes number 0 (§10 there),
  so the synthetic pad drives index 1, which is not live, and no projectile is thrown; `projectile-spawns` then fails
  with count 0 and lists client 3's `[Standin.Pad]` lines.
- **Why 265 m.** The late client must see duelists at least 250 m from every spawn point: the evict radius of 182.66 m
  plus `R_t` of 64 m (task 76's design, F9), so its starts are off every spawn target's disc. It must also see them at
  most 600 m from the nearest. The duelists are 263.8–264.8 m from the nearest spawn point when client 3 joins. 265 m also
  lets REF run the same walk at K = 8. Before task 77b, the ring's cells held grid slots, and a body past x ≈ 329 m (sim)
  reaches their K = 8 partners at x = 448 m. 58 + 265 = 323 m stays short of that.
- **No ringout.** SeededTerrain 7 is unbounded, its heights −6 to 6 m, and the kill plane is at −11 m. A hit cannot
  carry a brawler off the terrain or below the plane, so the scenario has no ringout. `baseline.json` records each
  peer's `[Ringout.death]` count (`notes.ringout_deaths`, 0 in every run).
- **`--grid-k none`** passes no `--grid-k` (the stand-in's default, 8), for a build without the flag. **`--no-combat`**
  drops the `attack` and `guard` lines, and the late client's pad lines and its `--devices`, for a build whose script
  parser lacks them. Both exist for REF (below).
- **`--late-provider-delay <S>`** gives client 3 alone `--provider-delay S` (§8, `Standin-rationale.md` §5), so its
  start must wait for its ground: the start gate's control (the seen-failing cases, below).
- **`run.json`** adds `terrain_seed`, `anchor`, `grid_k`, `walk_seconds`, `combat`, `join_tick`, `server_address`,
  `bind` and `late_provider_delay`. The other scenarios refuse the duel's options (exit 2).

**The checks** (`duel_check.py`; 52 in all, 45 for a `--no-combat` run; task 11's checks run per client against the
server):

| Check | Passes when |
|---|---|
| `exit-codes`, `no-og-check-failed` | as in §8, over the four roles |
| `world-lines` | every peer's `[Terrain.World]` line shows the run's K (`run.json`'s `grid_k`, 8 for `none`), `slots=` K² plus `reserved=`, and one `reserved=` value on every peer |
| `hits:<role>` (server, client 1, client 2) | the peer logged og-brawler's `[Machine.transition] id=<X> tick=<t> <state> -> HitFlinch (inbound hit, …)` for each duelist's sim id. That line comes from the attack machine (`DAttackMachineSimulation.h`), on the tick the hit routing (`BrawlerHitRoutingSystem.h`) delivered the inbound hit. The evidence also lists the `GuardFlinch` ticks and the attack starts. Skipped for a `--no-combat` run |
| `guard` | one `[StaticStream.Guard]` line, the same on every peer, whose G equals the formula (§8) |
| `agreement:<client>` (3) | the server's hits and blocks (`-> HitFlinch (inbound hit` and `Attacking -> GuardFlinch (guard blocked)`) with a tick inside the client's stepped ticks equal the client's **final** transitions. A client logs a transition again each time it re-simulates the tick, so its final ones are those of the last pass of each tick. A pass of tick T starts at `[PredictionSimulation] tick=T` or `[Resim.Pre] tick=T`. A `kind=Stall` line repeats the current tick with the state already changed, so it starts no pass. The stepped ticks run from the client's first pass tick to its last. Gated only when no client stalled (as in `horizon`). Otherwise the check passes, reports the authority-only and client-only outcomes, and says "reported, not gated". Skipped for a `--no-combat` run |
| `horizon:<client>` (3) | as §8's `horizon`, per client. On a **windowed** client (its `run.json` command has no `--headless`), a window that holds the client's own stall is printed and not gated. A stall is a log gap of 250 ms or more after `[OgBevy.Peer] session started`. Its window is the `[Terrain.Horizon]` window the gap ends in. A window above the configured lead with no stall still fails. Headless clients are unchanged |
| `chunk-hashes:<client>` (3) | the coordinates the server and that client both added have one hash each |
| `chunk-slots`, `streamed`, `rule-r-inserts`, `late`, `slot-collisions` | as in §8, over every peer |
| `client-settles:<client>`, `no-fall-through:server/<client>`, `no-fall-through:<client>`, `grounded-height:server/<client>`, `grounded-height:<client>`, `drop:<client>` (6 per client) | §8's checks of the client's own brawler, on the server's trace and its own |
| `crossings:<duelist>` (2) | the server's trace of the duelist changes chunk at least 3 times. The walk is straight, so no corner is required |
| `late-join-distance` | when the server spawns client 3's brawler, each duelist's last server sample is at least 250 m from every spawn point and at most 600 m from the nearest. The spawn points are the server's eight `[Terrain.Target]` lines plus the anchor |
| `condition-c:<client>` (3) | every `[Terrain.Registered]` start has `T_end − authorityTick ≤ budget` (below) |
| `late-near-starts:<client>` (3) | no `[Terrain.Late]` onset's chunk is within G of a `[Terrain.Start]` position of that client: the horizontal distance to the chunk's square, in the world frame. `[Terrain.Start]` logs x and z in the sim frame (metres from the anchor) and `[Terrain.Late]` a world chunk coordinate, so the check adds `run.json`'s anchor (`duel.ANCHOR` without one) to the start. `notes.starts` keeps the logged sim frame (`notes.starts_frame`) |
| `no-waits:<client>` (3) | no `[Warning][SimHost.ClientStart] … waits to start` line |
| `projectile-spawns` | the server logged exactly one projectile spawn request for client 3's sim id (`[Machine.transition] id=<X> tick=<t> Idle -> Attacking (Hadouken, projectile spawn requested)`, or `Attacking -> Attacking (Hadouken repeat, …)`), and as many ends of that brawler's projectiles (`[Projectile.lifetime]`, `.hit`, `.block` or `.cancel` with a slot), so the request became a projectile. The expected count, 1, is the checker's own constant, not read from the plan, so a run without the step fails with count 0. The evidence lists the spawn and end ticks, any `[Projectile.poolFull]` drop and client 3's `[Standin.Pad]` lines. Skipped for a `--no-combat` run |

**The per-start report** (task 76's design §8.2; `duel_check.start_report`; printed, and kept in `baseline.json` under
`notes.starts`), per client and sim id:
- From `[Terrain.Registered] simId=X tick=t authorityTick=T_h age= budget=`: `age`, `budget`.
- **`T_end`** is the `predictionTick` of the first `[Resim.Finish]` that follows, in log order, the id's first
  `[Verbose][ResimProbe.Landing] id=X` line with `site` other than `Discarded` **logged after the id's
  `[Terrain.Registered]` line**.
  - A landing's tick is the authority snapshot's tick, which trails the prediction tick. So the start's own landing can
    carry a tick below `t`, and log order, not the tick, makes it the start's landing (task 80; gate 21's review, F-1).
  - `[Resim.Finish]` carries no id, so "the next one in log order" is the attribution. It can only be late, so the
    check is conservative.
  - `lineage = T_end − t`. **Condition C:** `T_end − T_h ≤ budget`. A start with no such landing or finish fails.
- `waitedFrames` and `waitedSeconds` from `[Terrain.Start]`. The largest `waitedSeconds` of `[SimHost.ClientStart]` and
  the largest `waitedFrames` are reported per client, under `notes.waits`.
- **Disagreeing landings:** the `[Verbose][DivergenceProbe.Correction] id=X … correct=0` lines with tick in
  `[t, t + 120)`. A build before task 76d has no `[Terrain.Registered]` line, so the report also counts them from the
  id's first `[ResimProbe.Landing]` tick, the anchor a REF log has too.

**The rates** are §6's, per client (not gated), printed beside task 12's client-1 figures: 0.44 resims per minute and
3572 corrections per minute. Corrections count every authority state compared, 120 per window, so that rate is a clock
(task 12's report). The resims are the comparable figure.

**Measured** (`t20_final1`–`t20_final3`, 2026-12-03, the host checked before and after with no game running): 48 of 48 in
each. On every peer, `K=16 slots=264 reserved=8`. Every peer logs the same transitions in every run: client 2 hit at
tick 406, client 1's `GuardFlinch` at 546, client 1 hit at 706 and client 2 hit at 826. 32 coordinates were added, each
in one slot. There were no `[Terrain.Late]`, `[Terrain.SlotCollision]` or waiting lines. Per start, `age` was 5–9 ticks,
`lineage` 3–5, and `T_end − T_h` 8–13 against a budget of 77. `waitedFrames` was 0–3, and the largest `waitedSeconds` of
`[SimHost.ClientStart]` was 0.067. Each start had 1–2 disagreeing landings. Each duelist had 3 resims in 309 s
(0.58 per minute), one per start, against task 12's 0.44. The late client had 3–6 resims in 30 s. Corrections ran at
3586–3588 per minute. Task 80's checker (51 checks) gives 51 of 51 on each of the three runs. Every `agreement` check is
gated, because no client stalled, and every one agrees.

**REF** is og-brawler-bevy before task 76d (`git archive` of f8fd07a, built against the same `extern/`). It has no
`--grid-k` and no `attack` or `guard`, so REF and CAND ran `--grid-k none --no-combat --bind 127.0.0.1`, interleaved REF,
CAND, REF (`t20_ref1`, `t20_cand1`, `t20_ref2`). CAND passed 45 of 45 (no `hits` checks without combat). REF failed the 7
checks that read lines added since: `world-lines` (no `K=`) and `condition-c` and `late-near-starts` on each client (no
`[Terrain.Registered]` or `[Terrain.Start]`). REF's clients put every brawler, their own too, at the anchor, (29 952, 29 952),
for 4–8 trace samples before its first correction. CAND's first sample of each was at the authority's position. On REF,
the late client had 38–39 disagreeing landings in the 120 ticks from each duelist's first landing, and the duelists 1–2
for each start. CAND had 1 for every start.

**The seen-failing cases** (task 20's notes have the commands and the logs):
- **`condition-c`:** a copy of a passing run with one `[Resim.Finish]` moved to `T_end` 16 963 (`T_h` 16 885, budget 77)
  FAILS `condition-c:client3` with {1: (78, 77)}.
- **`no-waits`:** a copy with a `waits to start` line FAILS `no-waits:client3`. Also, a real run with
  `--late-provider-delay 5` (client 3's chunks held 5 s) logs 4 waiting lines and FAILS only `no-waits:client3`, with the
  largest `waitedSeconds` 5.022.
- **The start gate:** the same delayed run on a build whose `gateClientStart` always passes the ground test
  (`OgbCapi-guards.md` G-16) starts duelist 2 on client 3 at sim x = 321.8 with `needed=0`. It then logs `[Terrain.Late]
  coord=473,468 nearest=0.000` under that duelist, and that chunk is never added before the session ends 30 s later. It
  FAILS `late` and `late-near-starts:client3` (46 of 48): six onsets within G of the starts of duelists 1 and 2, at
  0–6.68 m. The gap for (472, 468), 1.839 m, equals the line's own `nearest=`.
- **The knob:** a stand-in that sets `grid_k` after `WorldConfig::from_manifest` logs `K=8 slots=72` on every peer, and
  `world-lines` FAILS.
- **K = 8 at 300 m:** `--grid-k 8 --walk-seconds 300` FAILS `slot-collisions`: coordinates (467, 467) and (475, 467) share
  slot 27, and (467, 470) and (475, 470) slot 51. Relative to the anchor's chunk these are (−1, −1)/(7, −1) and
  (−1, 2)/(7, 2), task 77's geometry.
- **Task 80's cases** (task 80's notes have the scripts and the logs). Each is a copy of a kept run with one doctored
  client log:
  - **`condition-c`:** `t20_final1`'s client 3, with the `[Resim.Finish]` that ends sim 1's start moved from 16 897 to
    16 963 (`T_h` 16 885, budget 77), FAILS `condition-c:client3` with {1: (78, 77)}.
  - **`horizon`, windowed:** gate 21's `rv21_duel_far_1` passes `horizon` on both duelists: each has 5 windows above the
    configured lead, and every one holds a stall. With a stall-free window of client 1's raised to lead 7, it FAILS
    `horizon:client1`. The same window with a 400 ms stall added passes, and the stall is printed.
  - **`horizon`, headless:** the same run's client 3 (headless), given a 400 ms stall and lead 7 in one window, FAILS
    `horizon:client3`.
  - **`agreement`:** gate 21's `g21_duel_far_noshots_2` (no client stalled), with a hit of sim 2 at tick 1200 inserted on
    client 1, FAILS `agreement:client1`. The same insertion in the stall run `rv21_duel_far_1` is reported, not failed.
  - **Gate 21's `g21_duel_far_1`** prints its 8 capture stalls per duelist with their windows. It FAILS `horizon` only
    on one stall-free lead-7 window per duelist (prediction ticks 6575 and 6673): a one-tick excursion after a server
    hiccup, which gate 21's review recorded as the exception. The check is right to fail it.
- **The checker:** `test_duel_check.py` passes a synthetic clean run (52 of 52) at the anchor 0 and at `duel.ANCHOR`,
  and poisons one clause per check. At `duel.ANCHOR`, a `[Terrain.Late]` at a start's chunk fails `late` and
  `late-near-starts`, and one two chunks further fails only `late`. Each of 13 mutants of `duel_check.py`, each turning
  one check into an always-pass or dropping one clause, makes the self-test fail. One of them drops the anchor term
  from `late-near-starts`, and only the anchored case catches it (task 20 rework 1).
  - **Task 80** adds cases for the attribution, the windowed `horizon` and `agreement`. Against them, the pre-task
    `duel_check.py` fails 11 tests, and each of 19 further mutants fails at least one. The mutants:
    - the old attribution, the `T_h` rule, and Discarded landings taken;
    - for `horizon`: never windowed, always windowed, no exclusion, every window excluded, stalls before the session
      start, thresholds of 1 s and of 100 ms, and stalls assigned to the window before;
    - for `agreement`: always passing, always gated, either side ignored, no stepped span, a `Stall` line starting a
      pass, `[Resim.Pre]` starting none, and earlier passes kept.
  - **og-brawler-feature-separation task A21** adds the held projectile's cases. `projectile-spawns` alone fails with no
    request, with a second request (a repeat, ended or not), with a request and no end, with a second end and no second
    request, with a request dropped by a full pool, with the request on another brawler's id, and with the request on
    client 3's own log only. Another brawler's own projectile beside client 3's passes, and a `--no-combat` run has no
    such check. A further case pins client 3's script lines and that only client 3 gets `--devices`, and only in combat.
    Each of 7 mutants of the check fails the self-test: always passing, the ends clause dropped, more ends than requests
    allowed, any sim id counted, at least one instead of exactly one, client 3's log read instead of the server's, and
    the repeat not counted.
- **The held projectile, real runs** (og-brawler-feature-separation task A21, 2026-12-08, built against og-brawler-unreal's
  working tree with `OGB_SOURCE_ROOT`, no game running): a full duel passes 52 of 52, and `events_check.py` passes. The
  server logs client 3's spawn request at sim tick 17 490 and its `[Projectile.lifetime]` end at 17 543, and client 3
  logs `[Standin.Pad] connected … name=standin pad 0`. The same duel from a copy of `tools/scenario` whose
  `duel.py` has the step deleted (no pad lines, no `--devices`) fails only `projectile-spawns`, with count 0 (51 of 52).

## 10. Gameplay events: `events_check.py`, `--kill-plane` and the `host_match` scenario (task 29)

```
python tools/scenario/run.py duel --tag <T> --kill-plane 1.0
python tools/scenario/run.py host_match --tag <T>
python tools/scenario/events_check.py runs/<T> [--match]
python tools/scenario/test_events_check.py
```

`events_check.py` holds each peer's `[OgBevy.Event]` lines against the simulation's own lines in the same log:
`[Ringout.death]`, `[Ringout.respawn]` and `[Machine.transition] ... -> HitFlinch`, each keyed by (kind, tick, id).

- **The server:** every logged transition has exactly one `confirmed` event with its tick and id (`server:ringout_death`,
  `server:respawn`, `server:hit`: none dropped, none doubled, none the server never logged), and every server event is
  a plain `confirmed`, never predicted first (`server:all_confirmed`).
- **Each client:** at most one record per key and state (`one_record_per_state`); every `confirmed` key is one the
  server logged (`confirmed_by_server`); every predicted key the server never logged is flagged `never_confirmed` once
  the client's newest observed tick is 24 ticks past it (`unconfirmed_flagged`, twice the C ABI's tolerance); and a
  transition the client logged more than once, as resimulations re-log it, has one record per state
  (`relogged_once`). Keys flagged `never_confirmed` though the server logged them are reported, not failed
  (`OgbEvents-rationale.md` §6).
- **`--match`:** the server's `[OgbCapi.Command]` lines start with `start_match`, two `spawned`, `stop_match`, two
  `despawned`, `start_match` and two `spawned` (`server:match_round_trip`); the first two despawns are the stop's
  (`server:stop_despawns`); and no `[OgBevy.Command]` was refused (`server:commands_ok`).
- **`--kill-plane <h>`** (`duel` only) passes the plane to every role and records it in `run.json`. The duel's walkers
  stand 1.4 to 3.0 m up in the sim frame on terrain seed 7, so 1.0 kills a walker that walks off the high ground and
  respawns it at the ring. ⚠ The respawn is a teleport: `check.py duel`'s terrain and late-join checks assume none, so
  they fail on a kill-plane run; run `events_check.py` on it, and `check.py duel` on a duel without the plane.
- **`host_match`** (`host_match.py`): a server with `--host-spawns` and two idle clients. The server's script starts a
  match at tick 120, stops it at 720 and starts another at 960; the clients quit at 1440 and the server at 1560, so the
  second match ends by disconnects (`why=disconnected`).
- **`test_events_check.py`** runs the check on written logs: a passing run, then a dropped event, a doubled event, an
  event the server never logged, a server event not plainly confirmed, a prediction confirmed though the server never
  logged it, an unflagged prediction (and a recent one, which passes), a repeated record of a re-logged transition, and
  a match with no stop or a refused command; each fails its own check.
