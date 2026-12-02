<!-- SPDX-License-Identifier: BUSL-1.1 -->
# The scenario harness — rationale

For `tools/scenario/` (og-brawler-bevy task 6; the `coop` scenario, task 55): `scenario.py` (the timeline and the
scripts), `run.py` (runs one scenario as processes), `check.py` (checks a run's logs) and `test_check.py` (its
self-test); for `coop`, `coop.py`, `coop_check.py` and `test_coop_check.py` (§7); for `terrain_walk`, `terrain_walk.py`,
`terrain_check.py` and `test_terrain_check.py` (§8). It is og-sim-session's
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
<!-- lint-external-ref: t11_run1 -- a run's tag: run.py's output folder runs/t11_run1, which git ignores and the lint does not index -->
<!-- lint-external-ref: t11_run3 -- a run's tag: run.py's output folder runs/t11_run3, which git ignores and the lint does not index -->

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
       [--client-anchor <X,Y,Z>] [--anchor-range <M>] [--allow-busy] [--exe <standin.exe>]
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
  stand 300 ticks; quit at 8100. The server quits 120 ticks later. The walk speed is 1 m/s; og-brawler's input has no dash
  (`OgbWorld-rationale.md` §11), so no leg dashes.
- **`--allow-busy`** runs the scenario while a game or an editor runs (a headless run is allowed then); `run.json` records
  the busy list either way.

**The checks** (`terrain_check.py`; one row per check, every clause seen failing in `test_terrain_check.py`, 32 poisons;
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
| `client-settles` | the client's own brawler is within 1 m of its spawn (the server's first sample) within 600 trace samples; the samples before are its pre-correction placeholder and are not checked below |
| `no-fall-through:<role>` | every sample has a surface under it, the root (the capsule centre) is never below the surface − 1 cm, and the capsule's bottom (centre − 0.96 m) is never below it either |
| `drop` | the server's first samples start at least 1.5 m above the rest height and land (30 samples in a row within 2 cm of it) within 180 ticks |
| `grounded-height:<role>` | from 60 samples after the landing, the height above the surface stays within 1 cm of the rest height, 1.06 m + 0.42 · (√(1 + slope²) − 1) for the triangle's slope |
| `crossings` | the server's samples of the brawler change chunk at least 3 times, with at least one corner: both coordinates in one sample, or an x and a z change within 60 ticks |

**Measured** (three runs, `t11_run1`–`t11_run3`): 16 of 16 checks each; 22 coordinates on both peers, equal hashes;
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
