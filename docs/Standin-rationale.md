<!-- SPDX-License-Identifier: BUSL-1.1 -->
# The stand-in app — rationale

For `apps/standin` (og-brawler-bevy task 6): the headless stand-in host. One process is one peer (design D4): an
authority (`--server`) or a client (`--client … --headless`), each a Bevy app of `MinimalPlugins` and `bevy_og_brawler`'s
plugin (`BevyOgBrawler-rationale.md`). The scenario harness (`Scenario-rationale.md`) runs four of them, or three in the
`coop` scenario (task 55).

<!-- lint-external-ref: multi_threaded -- a Cargo feature of the bevy crate, enabled in apps/standin/Cargo.toml; the lint does not index Cargo.toml -->

## 1. The command line

```
standin --server --port <P> [--bind <A>] [--tag <T>] [--role <R>] [--script <F>] [--epoch-file <F>] [--seed <HEX64>]
        [--max-players <1..8>] [--max-local-players <1..4>]
standin --client --connect <A:P> --headless [--bind <A>] [--tag <T>] [--role <R>] [--script <F>] [--epoch-file <F>]
        [--seed <HEX64>] [--ready-timeout <S>] [--max-players <1..8>]
standin
```

| Argument | Meaning | Default |
|---|---|---|
| `--server --port P` | a dedicated authority bound to `<bind>:P` (1–65535) | — |
| `--client --connect A:P --headless` | a client of the server at the IPv4 `A:P`, bound to an ephemeral port on `<bind>`. `--headless` is required: the windowed client is task 16 | — |
| `--bind A` | the IPv4 address to bind | `127.0.0.1` (loopback only, so no firewall prompt) |
| `--tag T`, `--role R` | the log goes to `runs/T/R.log`, relative to the working directory (letters, digits, `_`, `-`, `.`) | `standin`; `server` or `client` |
| `--script F` | the script (§2) | none: no input, no quit |
| `--epoch-file F` | a file holding the script's epoch, Unix seconds as text; read every frame until it exists | none: the epoch is the moment the session starts |
| `--seed HEX64` | the 32-byte build-identity seed, part of the world identity (`OgbCapi-rationale.md`) | 32 × `0x5A`, the headless test's identity bytes |
| `--ready-timeout S` | seconds a process may take to start its session | 20 |
| `--max-players N` | `ogb_peer_config`'s `max_players`: the brawlers the server seats. A client uses it only in its session-full notice, so a scenario passes the server's value to its clients too | the ABI's default, 8 |
| `--max-local-players N` | server only: `max_local_players_per_connection`, the local players the server seats per connection (a client's own value is unused, so a client refuses the flag) | the ABI's default, 4 |

With no argument it prints the ABI version, the backend token and the usage, and exits 0 (task 5's check). A malformed
command line prints the reason and the usage and exits 2.

**The world** is fixed: the C ABI's default floor (a box of half extents (15, 0.5, 15) m centred at (0, −0.5, 0)), the
authored kill plane, and eight spawn points on a circle of radius 3 m at height 1.2 m, `spawn_00` at (3, 1.2, 0) and
the next ones in steps of 45° from +x toward +z (`spawn_01` at (2.1213, 1.2, 2.1213)). Every peer of a session must have the same world, because it is part of
the world identity; only `--seed` varies it from the command line.

**Headless:** `MinimalPlugins` (task pools, frame count, time, schedule runner) with `ScheduleRunnerPlugin::run_loop`
at 10 ms, which sleeps away the rest of each 10 ms frame: 100 Hz. No window, no renderer. The app enables Bevy's
`multi_threaded` feature, so the plugin's non-`Send` systems run under the executor a host game uses.

## 2. The script

One command per line; `#` starts a comment; blank lines are skipped.

```
<tick> move <x> <z>              local player 0 walks in the world direction (x, 0, z); x² + z² ≤ 1
<tick> idle                      local player 0 stands
<tick> local <i> move <x> <z>    local player i (0 to 3) walks
<tick> local <i> idle            local player i stands
<tick> join_local                ask the server for one more local player (RequestLocalPlayerJoin)
<tick> leave_local               ask the server to remove the highest local player (RequestLocalPlayerLeave)
<tick> quit                      stop the session and exit 0
```

- **The tick** is the script's own clock: `floor((now − epoch) × 60)`, with `now` the host's Unix time. Before the
  epoch the script does nothing. Each frame applies, in order, every command whose tick has come; the last `move` or
  `idle` stays the input until the next one.
- **Ticks must not decrease, and nothing may follow `quit`.** A malformed script is refused at start with its line
  number (exit 2).
- **`move x z`** becomes og-brawler's synced input: `move_direction_world` = (x, 0, z), `move_stick` = (x, −z) (forward
  is −z), and `aim_direction` = (x, 0, z), or (0, 0, −1) when both are 0. `idle` is neutral with the aim (0, 0, −1).
  og-brawler's movement reads `moveDirectionWorld` (`BrawlerMovementSimulation.h`), at the shipped walk speed of 1 m/s
  (task 4's notes §4).
- **The input** goes to the plugin's `LocalScriptedInputs.players[i]` in `First` (`i` 0 without `local`); the plugin
  posts it in `PreUpdate` while a client's session runs. The authority posts nothing (the C side refuses input there,
  `WrongRole`). An index that is not live is dropped and counted by the C ABI, so a script may start a player's input
  before its join is granted.
- **`join_local` and `leave_local`** write the plugin's request messages in `First`; the plugin sends them in
  `PreUpdate` (`BevyOgBrawler-rationale.md` §9). `join_local` asks for the lowest index not yet wanted and `leave_local`
  removes the highest wanted one, never player 0, as og-brawler's Tab and End do. Only `move` and `idle` take `local`.
- **A shared epoch** is how separate processes keep one timeline: the harness writes one file that every process
  reads, as og-sim-session's headless scenario shares `scriptStartSeconds` between its threads.

## 3. The log

`runs/<tag>/<role>.log`, one line per record, flushed per line (the harness reads it while the process runs):

```
<unix seconds, 6 decimals> <seconds since start, 6 decimals> <LEVEL> <target> | <message>
```

The targets are `standin`, `bevy_og_brawler` (`BevyOgBrawler-rationale.md` §5) and `og_brawler::cpp` (the C++ lines,
text unchanged, `[Warning]`/`[Error]` prefixes included). Levels up to `Info` are written. A C++ line's time is when the
frame thread drained it, at most one frame after it was written. The stand-in's own lines:

| Line | When |
|---|---|
| `[Standin.Start] role=… mode=… bind=… seed=xxxx.. max_players=<N/default> max_local_players=<N/default> script_steps=… pid=… args=[…]` | first |
| `[Standin.Ready] role=<Role> port=<bound port> own_sim_id=<N> after=<s>` | the first frame the session runs |
| `[Standin.Own] sim_id=<N> registered` | a client, the first frame the entity of its local player 0 (`LocalBrawler` index 0) exists |
| `[Standin.Epoch] epoch=<unix>` | the epoch is known |
| `[Standin.Script] tick=… step_tick=… command=…` | each script command applied |
| `[Standin.Quit] tick=<t>` | the script's `quit` |
| `[Standin.Pose] tick=<t> sim_id=<N> x=… y=… z=…` | the authority only, once per 5 script ticks after the epoch: each brawler with an applied pose, world metres. The coop check reads the server's poses from it (`Scenario-rationale.md` §7) |
| `[Standin.Exit] code=<c> cause=…` | an error exit (§4) |
| `[Standin.End] exit=<c>` | last, after the app and the peer are dropped |

An `OG_CHECK` failure is printed by the C++ side to standard error, not to the log; the harness keeps each process's
standard output and error in `runs/<tag>/<role>.out.txt`.

## 4. Exit codes

| Code | Cause |
|---|---|
| 0 | the script's `quit` (or any clean `AppExit::Success`) |
| 2 | the command line, the script or the log file was refused |
| 3 | an `OG_CHECK` failure: the C++ side exits at once (og-simulation's `OGAssert.h` under `OG_CHECKS_LIVE`), with the message on standard error |
| 4 | the plugin recorded a peer error (`PeerStatus::error`), or the config was refused |
| 5 | the session did not start within `--ready-timeout` |
| 6 | a client's link went `Disconnected` (for example a handshake refused for a different world identity), with the reason in the `[Standin.Exit]` line |

Code 2 and a refused config end the process before the app is built. Every later exit but code 3 goes through
`AppExit`, so the plugin's `Last` system stops the peer and logs its counters before the process ends.
