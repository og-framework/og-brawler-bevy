<!-- SPDX-License-Identifier: BUSL-1.1 -->
# The stand-in app — rationale

<!-- lint-external-ref: Window::set_cursor_position -- a method of Bevy 0.19.1's Window (bevy_window), not a name of this tree -->
<!-- lint-external-ref: bevy_gilrs -- a Cargo feature of Bevy 0.19.1 (gilrs gamepad support), not a name of this tree -->
<!-- lint-external-ref: vec_map -- a crates.io package gilrs depends on, listed in Cargo.lock, not a name of this tree -->
<!-- lint-external-ref: SessionRoot -- a key of og-tools' og-project.psd1 schema (og-project.psd1 here), not a name of this tree -->
<!-- lint-external-ref: PlaceWindow -- a key of og-tools' og-project.psd1 schema (og-project.psd1 here), not a name of this tree -->

For `apps/standin` (og-brawler-bevy task 6; streamed terrain, task 11, §5; the floor and preload flags, task 12a, §6–7; the windowed client, task 16, §9; the render switches, task 78b, §13; the HUD, task 37b, §14; the kill plane and host-run matches, task 29, §15; og-tools' project file, task 84a, §16): the stand-in host. One process is one peer (design D4): an
authority (`--server`) or a client (`--client`), each a Bevy app of `bevy_og_brawler`'s plugin (`BevyOgBrawler-rationale.md`)
and either `MinimalPlugins` (headless) or, for a client without `--headless`, Bevy's `DefaultPlugins` and a window (§9). The scenario harness (`Scenario-rationale.md`) runs four of them, or three in the
`coop` scenario (task 55).

<!-- lint-external-ref: multi_threaded -- a Cargo feature of the bevy crate, enabled in apps/standin/Cargo.toml; the lint does not index Cargo.toml -->

## 1. The command line

```
standin --server --port <P> [--bind <A>] [--tag <T>] [--role <R>] [--script <F>] [--epoch-file <F>] [--seed <HEX64>]
        [--max-players <1..8>] [--max-local-players <1..4>] [FLOOR | TERRAIN]
standin --client --connect <A:P> [--headless | --screenshot-at <TICK>...] [--bind <A>] [--tag <T>] [--role <R>]
        [--script <F>] [--epoch-file <F>] [--seed <HEX64>] [--ready-timeout <S>] [--max-players <1..8>] [FLOOR | TERRAIN]
FLOOR:   [--floor-half-extents <X,Y,Z>] [--floor-centre <X,Y,Z>]                                  (§6)
TERRAIN: --terrain-seed <U64> [--spawn-centre <X,Z>] [--spawn-clearance <M>] [--provider-delay <S>]
         [--preload-target <X,Z>]... [--anchor <X,Y,Z>] [--anchor-range <M>] [--grid-k <1..16>]   (§5, §7, §8, §12)
standin
```

| Argument | Meaning | Default |
|---|---|---|
| `--server --port P` | a dedicated authority bound to `<bind>:P` (1–65535) | — |
| `--client --connect A:P` | a client of the server at the IPv4 `A:P`, bound to an ephemeral port on `<bind>`; with `--headless` it has no window, without it it is the windowed client (§9) | — |
| `--screenshot-at TICK` | windowed client only, repeatable (at most 32): saves a screenshot of the window once the script reaches that tick (§9). A server or a `--headless` client refuses it | none |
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

**The world**, with no FLOOR or TERRAIN flag: the C ABI's default floor (a box of half extents (15, 0.5, 15) m centred
at (0, −0.5, 0)), the authored kill plane, and eight spawn points on a circle of radius 3 m at height 1.2 m, `spawn_00`
at (3, 1.2, 0) and the next ones in steps of 45° from +x toward +z (`spawn_01` at (2.1213, 1.2, 2.1213)). Every peer of
a session must have the same world, because it is part of the world identity: `--seed`, the floor (§6), the terrain
(§5) and the spawn points (§7) all vary it, so every peer of a session takes the same values of them.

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
<tick> attack left|right <x> <z> local player 0 stands, aims along the unit (x, 0, z) and holds that attack button
<tick> guard <x> <z>             local player 0 stands, aims along the unit (x, 0, z) and holds the guard
<tick> local <i> attack …        local player i attacks; `local <i> guard …` guards
<tick> join_local                ask the server for one more local player (RequestLocalPlayerJoin)
<tick> leave_local               ask the server to remove the highest local player (RequestLocalPlayerLeave)
<tick> quit                      stop the session and exit 0
<tick> key <K> down|up           a synthetic key event; K is W, A, S, D, LeftShift, Tab, End, H or a digit (--devices, §10)
<tick> mouse left|right down|up  a synthetic mouse button event (--devices)
<tick> cursor <x> <y>            a synthetic cursor move to (x, y), logical pixels of the window (--devices)
<tick> look <dx> <dy>            a synthetic mouse motion, y down (--devices)
<tick> pad <k> connect           connects synthetic gamepad k (0 to 3), after pads 0 to k − 1 (--devices)
<tick> pad <k> stick left|right <x> <y>   sets that stick of pad k, each axis −1 to 1, y up (--devices)
<tick> pad <k> button <B> down|up         B is RightTrigger, RightTrigger2, LeftTrigger, North, View or a DPad button (--devices)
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
- **`attack left|right x z`** (task 20) is neutral movement with `aim_direction` = (x, 0, z) and `attack_left` or
  `attack_right` set; **`guard x z`** is the same aim with bit 0 of `flags`, og-brawler's guard (`GUARD_FLAG`). Like
  `move`, each stays the input until the next command, so a script holds a button for as many ticks as it waits before
  its `idle`. (x, z) must be finite and of length 1 within 10⁻³. Standing still, either button starts og-brawler's
  forward swing (`DAttackDirectionClassifier.h`). The `duel` scenario uses them (`Scenario-rationale.md` §9).
- **The input** goes to the plugin's `LocalScriptedInputs.players[i]` in `First` (`i` 0 without `local`); the plugin
  posts it in `PreUpdate` while a client's session runs. The authority posts nothing (the C side refuses input there,
  `WrongRole`). An index that is not live is dropped and counted by the C ABI, so a script may start a player's input
  before its join is granted.
- **`join_local` and `leave_local`** write the plugin's request messages in `First`; the plugin sends them in
  `PreUpdate` (`BevyOgBrawler-rationale.md` §9). `join_local` asks for the lowest index not yet wanted and `leave_local`
  removes the highest wanted one, never player 0, as og-brawler's Tab and End do. Only `move`, `idle`, `attack` and
  `guard` take `local`.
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
| `[Standin.Preload] targets=<n> slot0=(x, y, z) kept` | with `--preload-target`, after the config is built and slot 0 is checked (§7) |
| `[Standin.Ready] role=<Role> port=<bound port> own_sim_id=<N> after=<s>` | the first frame the session runs |
| `[Standin.Own] sim_id=<N> registered` | a client, the first frame the entity of its local player 0 (`LocalBrawler` index 0) exists |
| `[Standin.Epoch] epoch=<unix>` | the epoch is known |
| `[Standin.Script] tick=… step_tick=… command=…` | each script command applied |
| `[Standin.Device] <command>` | each synthetic device event written (`--devices`, §10) |
| `[Standin.Pad] connected entity=<entity> name=<name>` | `--devices`, each `Gamepad` entity the frame it appears, real or synthetic (`standin pad <k>`) |
| `[Standin.Camera] frame=<n> tick=<t> mode=<Solo/Shared/None> reseeded=… blending=… collided=… pitch=… yaw=… boom=… hfov=… eye=(x, y, z) local_presented=[ids] roots=[id:(x, y, z);…] requested=[indices]` | `--devices`, a started client, every frame after `Present`: the camera this frame solved, the local brawlers (index 0's and each Live player's) the peer presents this frame with their roots, and the indices still `Requested` |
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
| 2 | the command line, the script or the log file was refused, or `--preload-target` would move spawn slot 0 (§7) |
| 3 | an `OG_CHECK` failure: the C++ side exits at once (og-simulation's `OGAssert.h` under `OG_CHECKS_LIVE`), with the message on standard error |
| 4 | the plugin recorded a peer error (`PeerStatus::error`), or the config was refused (a bad anchor, a world too deep for it, or a spawn point beyond its range among them, §8) |
| 5 | the session did not start within `--ready-timeout` |
| 6 | a client's link went `Disconnected` (for example a handshake refused for a different world identity), with the reason in the `[Standin.Exit]` line |

Code 2 and a refused config end the process before the app is built. Every later exit but code 3 goes through
`AppExit`, so the plugin's `Last` system stops the peer and logs its counters before the process ends.

## 5. Streamed terrain (task 11)

- **`--terrain-seed <U64>`** streams og-terrain's `SeededTerrain` of that seed instead of the box floor: the world is
  `WorldManifest::new(&terrain, anchor, golden)` (the anchor 0 unless `--anchor`, §8), the golden hash being chunk (0, 0)'s, through og-brawler's
  `WorldConfig::from_manifest`, and the provider goes into `BrawlerTerrain`. Every peer of a session must take the same
  seed: another seed is another world identity.
- **`--provider-delay <S>`** wraps the provider in `DelayedTerrain`: a chunk the peer requests after its session started
  is offered S seconds after the provider produced it, in request order; the start set is not delayed, since the start
  waits for it. Every release logs `[Standin.ProviderDelay] released coord=… held=…s`, and the arming at the start
  `[Standin.ProviderDelay] armed delay=…s`. It is the scenario's guard-distance control (`Scenario-rationale.md` §8).
- **The spawn points** are the eight of the ring around `--spawn-centre <X,Z>` (default 0,0), each `--spawn-clearance <M>`
  (default 1.2) above the provider's surface (`PeerConfig::spawn_points_on`); `--preload-target` replaces slots 1 to 7 (§7).
- **`[Standin.Trace] tick=… sim_id=… local=… x=… y=… z=… ground=… gx=… gz=…`**: with terrain (or a floor flag, §6), every peer logs each
  presented brawler once per 60 Hz tick of its own steady clock from the session's start, with the provider's
  `height_at` under it and the surface gradient of the lattice triangle it stands over (og's diagonal,
  `TerrainProviderContract.md` §6). The scenario check reads it (`Scenario-rationale.md` §8). The tick is the peer's own:
  an authority's counters carry no tick (`OgbWorld-rationale.md` §5).

## 6. The flat floor (task 12a)

- **`--floor-half-extents <X,Y,Z>`** and **`--floor-centre <X,Y,Z>`**, each optional, set the box floor through
  og-brawler's `PeerConfig::floor`. A value that is not given keeps the C ABI's default (the `ogb_peer_config_init`
  value the stand-in reads back from the config), so with neither flag the world is §1's, unchanged.
- **Refused** (exit 2): a value that is not three finite numbers; an extent that is not positive (the C side refuses
  that config with `OGB_INVALID_ARGUMENT`); and either flag with `--terrain-seed`, because a peer that streams
  terrain builds no floor (`floorWorldOf` returns an empty world), so the flag would be silently ignored.
- **The trace:** with a floor flag, every peer logs `[Standin.Trace]` (§5) over the floor: `ground` is the floor's top
  (centre y + half extent y) where the brawler stands over the box's footprint, edges included, and `none` elsewhere;
  `gx` and `gz` are 0. With no floor flag the flat world logs no trace, as before.
- **Why:** gate 12's REF arm (og-brawler-bevy task 12a) walks terrain_walk's path, which ends near x = 92, on task 6's
  flat world; the default floor ends at x = 15. Gate 12's REF floor is half extents (60, 0.5, 20)
  at (45, −0.5, 0): its top stays at height 0, and it contains the default floor and the whole path.

## 7. Preload targets (task 12a)

- **`--preload-target <X,Z>`**, repeatable, at most 7, only with `--terrain-seed`: the targets replace the ring's spawn
  slots from slot 1 on, in order; each is placed `--spawn-clearance` above the provider's surface, like every spawn point
  (`PeerConfig::spawn_points_on`). The slots after the last target keep the ring's points.
- **Slot 0 never changes.** After the config is built, the stand-in builds the same command line without its targets
  and compares the two configs' slot 0, bit for bit; a difference ends the process with exit 2 before the app is built.
  A match logs `[Standin.Preload]`. A `const` assertion ties the limit 7 to the spawn slots after slot 0.
- **What the targets do:** the C side makes every spawn point a stream target (`OgbCapi.cpp`'s streamer setup), so a
  target's chunks within the teleport-target radius (64 m) join the start set, which the session applies before its
  first step when it holds at most 48 chunks (`OgbWorld-rationale.md` §4). They stay wanted for the whole session: the
  policy keeps a chunk near a target loaded and never evicts it.
- **What else changes:** the spawn slots are also og-brawler's ring-out respawn table (`[Ringout.spawnPoints]`), so a
  brawler that rings out may respawn at a target. The spawn points are part of the world identity (§1).
- **Why:** gate 12's CTRL arm (task 12a) preloads every chunk terrain_walk's walk wants. Its
  targets are (32, 32), (32, 96), (160, 32), (160, 96) and (232, 64): with slot 0 at (58, 58) they cover chunks
  cx −1..2 × cz −1..2, (3, −1..2), (4, 0) and (4, 1), the 22 a streaming run loads, all at tick 0.

## 8. The anchor (task 13)

- **`--anchor <X,Y,Z>`**, only with `--terrain-seed`: the sim frame's origin, f64 world metres, into the manifest
  (`WorldManifest::new(&terrain, anchor, golden)`); default 0,0,0. Every peer of a session takes the same one: another
  anchor is another world identity, and the handshake refuses it (exit 6). The stand-in chooses none.
- **`--anchor-range <M>`**, only with `--terrain-seed`: the anchor-distance limit (`WorldConfig::anchor_range_metres`);
  default the library's 4000 m. Task 14 sets it.
- `--spawn-centre` and `--preload-target` stay world metres: with an anchor, move the spawn centre with it. A spawn point
  beyond the range ends the process at creation with code 4 and `OGB_BEYOND_ANCHOR_RANGE` (18) in `[Standin.Exit]`; an
  anchor off the chunk grid with `OGB_BAD_ANCHOR` (16); a datum more than 500 m above the terrain's minimum with
  `OGB_WORLD_TOO_DEEP` (17). Each is seen in task 13's notes.
- The conversions are the C ABI's, through og-sim's `WorldAnchor` (task 27; `OgbWorld-rationale.md` §12): the stand-in
  hands world positions in and reads `ogb_pose::world` out, so `[Standin.Trace]` and `[Standin.Pose]` are in world metres
  at any anchor.

## 9. The windowed client (task 16)

A client without `--headless` adds, instead of `MinimalPlugins` and the 10 ms run loop:
- **`DefaultPlugins`** with one 1280×720 window (scale factor forced to 1, so the window and its screenshots are 1280×720
  on a scaled desktop too), `PresentMode::AutoVsync`, titled with the role, and a 60 fps cap on a display faster than
  60 Hz (`--cap-at off` drops both). Where the cap waits, the swap chain's frame latency and Bevy's pipelined rendering are the render switches
  (§13); by default the cap waits in Bevy's event loop, the swap chain holds at most one frame and rendering is not
  pipelined.
- **`BrawlerRenderPlugin`** (`BevyOgBrawler-rationale.md` §11): the brawlers and the terrain chunks.
- **The view:** a `Camera3d` (ACES-fitted tonemapping) named in `HostCameraLend`, so the plugin's camera (og-brawler's director, Solo or Shared) places it
  (`BevyOgBrawler-rationale.md` §11); a directional light of 10 000 lux without shadow maps, an ambient light of 250, and
  a sky clear colour. The camera's spawn pose is replaced from the first lent frame on.
- **Screenshots:** F12 saves `<role>_keyNNN_tick<T>.png`; each `--screenshot-at` tick saves `<role>_tickNNNNN.png` in the
  first frame whose script tick (from the epoch, as the script reads it, §2) is at or past it. Both go to
  `runs/<tag>/screenshots/` through Bevy's `Screenshot::primary_window()`, so they hold the window's own image, and each
  logs `[Standin.Screenshot] tick= path=`. A tick the window reaches late is taken late, and the line names the tick it was
  taken at.
- **Frame times:** from the session's start, the time between `Update` passes. When the app exits, `Last` logs
  `[Standin.FrameTime] frames= p50= p99= max=` in milliseconds (nearest-rank percentiles). At start it logs the render
  switches (§13): `[Standin.Render] cap_at=… frame_latency=… pipelined=… anatomy=… present_mode=…`.

The scenario harness still runs headless clients only (`tools/scenario/run.py` passes `--headless`). Task 16's windowed
run (a server and one windowed client on the terrain walk's script, `Scenario-rationale.md`) used a launcher of its own
that reuses the harness's functions, and `check.py` with the terrain walk's checks passed it, 16 of 16.

## 10. Devices (task 17b)

`--devices` (clients only) adds `bevy_og_brawler`'s `DeviceControlsPlugin`, so the keyboard, the mouse and the gamepads
drive the local players through `ogb_peer_set_controls` (`BevyOgBrawler-rationale.md` §12, `OgbControls-rationale.md`).
A headless client gets Bevy's `InputPlugin` too; the windowed one has it in `DefaultPlugins`. A player driven by its
devices ignores the script's `move` and `idle` from then on (`OgbCapi-guards.md` G-19); the plugin posts controls for
local player 0 every frame of the session, so under `--devices` player 0 follows its devices only.

- **Synthetic devices.** The script's `key`, `mouse`, `cursor` and `look` commands write Bevy's own input messages
  (`KeyboardInput`, `MouseButtonInput`, `CursorMoved`, `MouseMotion`) in `First`, after the script step, to the primary
  window (a placeholder entity when headless). Bevy's `InputSystems` turn them into `ButtonInput` and
  `AccumulatedMouseMotion` in `PreUpdate`, and the plugin reads those as it reads real devices. Nothing touches the OS:
  the cursor is a `CursorMoved` message, never `Window::set_cursor_position`, which would move the real mouse pointer
  (`BevyOgBrawler-guards.md` G-04). Each event logs `[Standin.Device] <command>`.
- **Synthetic gamepads** (task 57). `pad <k> connect` spawns an entity and writes what gilrs's event system writes for a
  pad it found (`GamepadConnectionEvent` and `RawGamepadEvent`, named `standin pad <k>`); `stick` and `button` write
  the raw axis and button events for it. Bevy's gamepad systems then make it a `Gamepad`, and the plugin numbers it by
  connection order (`BevyOgBrawler-guards.md` G-05), so with no real pad connected, pad k drives local index k. A pad
  connected out of order is refused with a `[Standin.Pad]` warning. `[Standin.Pad] connected` lines name every
  `Gamepad`, so a run shows whether a real pad took a number.
- **The local co-op keys** (task 57): `key Tab` and `key End` press og-brawler's add and remove keys; the plugin writes
  the join and leave requests (`BevyOgBrawler-rationale.md` §9), as the script's `join_local` and `leave_local` do
  without devices.
- **A script with a device command needs `--devices`**; without it the stand-in refuses the script at start (exit 2).
- **Real gamepads.** The stand-in enables Bevy's `bevy_gilrs` feature (only here; `bevy_og_brawler` leaves it to the
  host, `BevyOgBrawler-rationale.md` §1). The windowed client has `GilrsPlugin` in `DefaultPlugins`; `install` adds it
  when the app does not have it yet, so a headless `--devices` client reads real gamepads too. gilrs spawns a `Gamepad`
  entity per connected pad and writes its raw events before `InputSystems`; the plugin reads those entities like any
  other. Cargo.lock gained 11 packages: `bevy_gilrs`, `gilrs`, `gilrs-core`, `vec_map`, `fnv` and `pkg-config` (MIT or
  Apache-2.0, as a choice), `objc2-io-kit` (Zlib, Apache-2.0 or MIT), `inotify` and `inotify-sys` (ISC), `libudev-sys`
  (MIT) and `nix` 0.31.4 (MIT). A Windows build compiles only `bevy_gilrs`, `gilrs`, `gilrs-core`, `vec_map` and
  `fnv`; the rest are gilrs's Linux and macOS backends and `libudev-sys`'s build tool.
- **The gilrs check** (`devices.rs`, `the_devices_install_gilrs_and_read_its_gamepad_entities`): a headless
  `install` has `GilrsPlugin`, and a `Gamepad` entity connected with the messages gilrs's event system writes
  (`GamepadConnectionEvent` and `RawGamepadEvent`, then a button and an axis) reaches local player 0's controls. gilrs's
  own state is private, so the test cannot see whether it found the host's devices; with a real pad connected, the
  test pad is not index 0 and the test checks only that it drives no player that is not live.
- **The pad check** (`devices.rs`, `the_scripts_pads_connect_in_order_and_pad_k_reaches_index_k_only_while_it_is_live`,
  task 57): pad 1's connect before pad 0's is refused; pads 0 and 1 connect with their names; pad 0's left stick reaches
  index 0, and pad 1, whose index is not live, sends nothing.

## 11. The visualization (task 19)

<!-- lint-external-ref: bevy_gizmos_render -- a Cargo feature of Bevy 0.19.1 (gizmo rendering), enabled in apps/standin/Cargo.toml; the lint does not index Cargo.toml -->

A windowed client adds `bevy_og_brawler`'s `BrawlerVizPlugin` beside `BrawlerRenderPlugin`
(`BevyOgBrawler-rationale.md` §13), and the app turns on Bevy's `bevy_gizmos_render` feature so the gizmos draw. A
headless client draws nothing. The task-19 windowed run (`impl/tasks/19/windowed.py`: walk, cursor aim, both attacks,
guard, hold S and tap the right button for a projectile) logged `[OgBevy.Viz] frames=703 ... capacities=[1664, 1664,
3968] capacity_changes=0 overflow_total=0`.

## 12. The slot grid K (task 20)

- **`--grid-k <K>`**, only with `--terrain-seed`: K of the terrain's slot grid, 1 to 16 (`MAX_GRID_K`, the ABI's
  `OGB_MAX_GRID_K`). Anything else is refused (exit 2). `terrain_world` sets `manifest.slots.grid_k` after
  `WorldManifest::new` and before `WorldConfig::from_manifest`, which copies it into the C manifest. Without the flag the
  manifest keeps `SlotScheme::STANDIN`, K = 8.
- K is in the manifest's identity, so every peer of a session takes the same one; another K is another world, and the
  handshake refuses it. The `[Terrain.World]` line shows it (`K=… slots=…`, slots = K² plus the reserved cells).
- The `duel` scenario passes `--grid-k 16` to every peer (`Scenario-rationale.md` §9).
- **The checks:** `args.rs`'s `the_grid_k_takes_1_to_16_and_needs_the_terrain` (0, 17, −1, 8.5 and a word refused, 16
  without `--terrain-seed` refused), and `main.rs`'s `the_grid_k_reaches_the_world_and_its_range_is_the_librarys` (K
  reaches the world config; `MAX_GRID_K` passes og-brawler's own check and `MAX_GRID_K + 1` fails it, so the constant
  cannot drift from the ABI's; K = 16 changes the world identity, K = 8 does not), and
  `the_grid_k_flag_reaches_the_peer_config` (`--grid-k` through `Args::parse` and `peer_config` reaches the world
  config, 8 without the flag; it fails if the call drops `args.grid_k`).

## 13. The render switches (task 78b)

<!-- lint-external-ref: PipelinedRenderingPlugin -- Bevy 0.19.1's pipelined rendering plugin (bevy_render), not a name of this tree -->
<!-- lint-external-ref: WinitSettings -- Bevy 0.19.1's winit update settings resource (bevy_winit), not a name of this tree -->
<!-- lint-external-ref: UpdateMode::Reactive -- a variant of Bevy 0.19.1's UpdateMode (bevy_winit), not a name of this tree -->
<!-- lint-external-ref: desired_maximum_frame_latency -- a field of Bevy 0.19.1's Window (bevy_window), not a name of this tree -->
<!-- lint-external-ref: QueryPerformanceCounter -- a Win32 function (kernel32), not a name of this tree -->
<!-- lint-external-ref: render_system -- Bevy 0.19.1's render system (bevy_render renderer), not a name of this tree -->
<!-- lint-external-ref: TimeSystems -- Bevy 0.19.1's time system set (bevy_time), not a name of this tree -->

The windowed client's frame, from the key to the screen. Four switches, windowed clients only (a server, the info mode
and a `--headless` client refuse each of them, exit 2):

| Switch | Values | Default | What it changes |
|---|---|---|---|
| `--cap-at` | `first`, `last`, `loop`, `off` | `loop` | where the 60 fps cap waits, or no cap |
| `--frame-latency` | `bevy`, `1`, `2`, `3` | `1` | the window's `desired_maximum_frame_latency`: `bevy` leaves it unset (Bevy's own, 2) |
| `--pipelined` | `on`, `off` | `off` | Bevy's `PipelinedRenderingPlugin`: `off` disables it in `DefaultPlugins` |
| `--anatomy` | flag | off | logs one `[Standin.Anatomy]` line per frame when the app exits |

**The cap.**
- `last` (task 16's cap, the default before 78b): the last system of `Last` sleeps until 16.67 ms after its previous wake.
  The sleep sits between the frame's pose write and Bevy's extraction, so it adds a frame to everything the frame shows.
- `first`: the same sleep, first in `First` (before `TimeSystems` and the script step). It sits between winit's pump and
  the input read, so the input waits instead; the latency does not change.
- `loop`: no sleep system. The stand-in inserts `WinitSettings` with `UpdateMode::Reactive` and a 16.67 ms wait for both
  focused and unfocused windows, reacting to no event. Bevy's winit loop waits in the event loop, where key messages
  arrive, and starts each update on a 16.67 ms schedule (a late update starts at once and the schedule restarts from it,
  so it never runs above 60 fps). The input is pumped right before the update that reads it.
- `off` (task 91): no cap. `PresentMode::AutoNoVsync`, and `WinitSettings::continuous()`, so the window updates as fast
  as it renders, focused or not. It is for measuring a frame-rate-dependent path at a high, uncapped frame rate, as the
  host game runs; task 91's windowed run compared the camera's rates there and at the default cap. `--anatomy` stamps
  the cap's place in `Last`, around no wait.

**Pipelined rendering** renders frame N on the render thread while the main thread runs frame N+1, so a frame's present
comes a frame after its update. `off` renders and presents in the same update.

**The maximum frame latency** is how many presented frames the swap chain may queue before a present waits. With the
event-loop cap, the update clock (16.6667 ms) and this display's refresh (16.6672 ms) are nearly equal, and the updates
gain on the display by about 2 ms a minute. With 2 the queue fills: a ten-minute run's present-to-screen time climbed
from 22 to 32 ms in five minutes and stayed there. With 1 the queue holds at most one frame and the time stays at or
below 16 ms; once that frame is queued, the render waits for the vblank on the main thread, and the window's input
waits with it.

**The defaults are `loop`, `1`, `off`.** Task 78b measured every switch alone and the combinations on the stand-in at
1280×720, VSync, 60 fps (input to display per scripted key; the report of its latency gate is in the initiative
workspace). Against task 16's `last`, `bevy`, `on` (about 40 ms at p50 and 60 ms at p99), these cut the input to
display of the key's own frame to about 24 ms (p99 32 ms) in every 40 s run, and to 29 ms (p99 45 ms) over ten
minutes. Only the event-loop cap keeps the display from showing a frame twice: the sleep caps run at about 17.0 ms a
frame against the 60 Hz display, which then shows a frame for two refreshes about once a second. `loop` with `bevy`
and `off` is faster at first (15 ms at p50 in a 40 s run) but its queue fills within minutes (42 ms at p50, 57 ms at
p99 over ten minutes), so it is not the default.

**The anatomy** (`anatomy.rs`, `--anatomy`) stamps each frame on the performance counter (`QueryPerformanceCounter`, the
clock PresentMon and the win32k trace use; elsewhere a monotonic clock):
- in the main world: the frame's start (first in `First`), the cap's start and end (around the sleep; both in `Last`
  with no sleep under `loop`), the input read (after Bevy's `InputSystems`, before og-brawler's controls) with the frame's
  key edges, `ogb_peer_frame`'s return with the prediction tick, the pose write (after og-brawler's `Present` set) with
  local player 0's root, and the end of the frame (`Last`) with its rendered model position;
- in the render world, through the frame's number extracted with it: the extraction, the start of Bevy's
  `render_system`, and its return (after the present).

When the app exits it logs `[Standin.Anatomy] qpc_frequency=… frames=… rendered=… cap_at=…`, then one line per frame:
`frame= first= cap_begin= cap_end= input= keys= peer_frame= tick= pose= root=x,y,z last= model=x,y,z extract= render=
presented=` (counter ticks; `-` where a stamp is missing), and once, at the first render, `[Standin.Anatomy]
adapter="…" backend=…`. A frame's present is the one that starts between its `render` and `presented` stamps, so a gate
can pair each key with the present that carried the frame that read it.

**The checks:** `args.rs`'s `the_render_switches_parse_on_the_windowed_client_only` (each value, the defaults, every
malformed value refused with its reason, each switch refused on a server and on a `--headless` client). Its default
case fails if a default changes (seen failing in task 78b with `pipelined` back on). `last`, `bevy`, `on` still give
task 16's frame.

## 14. The HUD (task 37b)

A windowed client adds `bevy_egui`'s `EguiPlugin` and `bevy_og_brawler`'s `BrawlerHudPlugin` (`BevyOgBrawler-rationale.md`
§14), with `bevy_egui`'s `render` feature, so the scoreboard, the controls HUD and the local-player notice draw over
the game. The co-op hint is on only with `--devices`, because only a client that reads devices can add a local player;
the windowed app logs `[Standin.Hud] coop_hint=0|1` at startup. A headless client draws no HUD. Task 37b's windowed
screenshots of one player, two local players and the cap notice are in its impl notes.

## 15. The kill plane and host-run matches (task 29)

- **`--kill-plane <height>`** sets the config's kill plane (`PeerConfig::kill_plane`), in metres in the sim frame: a
  brawler below it dies and respawns at a spawn point. A client predicts deaths with its own value, so a session's
  peers take the same one; the scenarios pass it to every role. The `duel`
  scenario passes it to every role when given (`Scenario-rationale.md` §10).
- **`--host-spawns`** (server only) turns off `seat_primary_on_connect`: the server seats nobody as clients connect, and
  its script seats them with `match start` and removes them with `match stop`, which write `PeerCommand(StartMatch)`
  and `PeerCommand(StopMatch)` (`BevyOgBrawler-rationale.md` §15). A script with `match` steps without
  `--host-spawns` is a usage error, as is `--host-spawns` on a client.
- Every peer logs the events the plugin polls as `[OgBevy.Event]`; the stand-in adds nothing to them.

## 16. Building and playing with og-tools (task 84a)

`og-project.psd1` at the repository root describes the stand-in to og-tools, so `ogbuild` and `ogplaytest`, run anywhere
in this repository, build it and start a local session. The schema and the routing are in og-tools' README ("Builds and
playtests from `og-project.psd1`").

- **`ogbuild`** runs `cargo build -p standin` at the root with `OGB_SOURCE_ROOT` unset, so it always builds from
  `extern/` (`OgbBuild-rationale.md` §6), even in a terminal that set it. Its log goes to `target\ogbuild`.
- **`ogplaytest`** starts the profile's server, then its clients 2 s later. A client waits up to its `--ready-timeout`
  (20 s by default) for the session, so a short lead is enough. The port is 7777.
  - **`default`**: a server and two windowed `--devices` clients.
  - **`solo`**: a server and one client.
  - **`far`**: `default` with task 20's far-world flags on every process (`--terrain-seed 7`, `--spawn-centre`,
    `--spawn-clearance`, `--anchor`, `--grid-k 16`).
- **Logs.** Each process gets `--tag <Tag> --role <Name>`, with `<Name>` `server` or `client<N>`. The stand-in then writes
  its own log (§3) at `runs/<Tag>/<Name>.log`, which is the session log og-tools reports (`SessionRoot` is `runs`, and
  `Log = 'Program'` leaves each console window to the process). Screenshots go to `runs/<Tag>/screenshots`, named by role.
- **Windows.** The stand-in takes no window position, so og-tools moves each client's window once it opens
  (`PlaceWindow`): side by side from the screen's left edge, at y = 40.
- **To stop**, close the client windows, then the server's console window (or press Ctrl+Break in it). The stand-in
  installs no console handler, so a Ctrl+C that reaches it ends it too; a shell that ignores Ctrl+C passes that on to
  the processes it starts.
- **`ogplaytest -Join`** adds a client to the newest folder under `runs/`. The scenario harness writes there too, so pass
  the session's `-Tag` when another run may be newer.
