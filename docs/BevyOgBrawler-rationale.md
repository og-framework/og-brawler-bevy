<!-- SPDX-License-Identifier: BUSL-1.1 -->
# bevy_og_brawler — rationale

For `crates/bevy_og_brawler` (version 0, og-brawler-bevy task 6; the camera lend, task 24a; local co-op, task 55;
streamed terrain, task 11, §10; drawing and the camera, tasks 16 and 57, §11; the visualization, task 19, §13; the HUD, task 37b, §14; the events and commands, task 29, §15): the
Bevy plugin that owns one og-brawler session peer and drives it from Bevy's schedule. It sits on the safe crate
`og-brawler` (`OgbCrates-rationale.md`) and adds no C++. Seven guards, in `BevyOgBrawler-guards.md`: G-01, an entity's tags
are its spawn's (§9); G-02, a brawler moves by its `Transform`, never by its mesh (§11); G-03 and G-04, the devices'
move keys and cursor (§12); G-05, the gamepads' connection order (§12); G-06, a departed player's input is cleared (§9); G-07, the events polled after stop (§15). The frame-thread rule is the compiler's (§2), and the camera lend's rules are its tests' (§7, §8).

<!-- lint-external-ref: EKeys -- Unreal Engine's key-name struct (InputCoreTypes), not a name of this tree -->
<!-- lint-external-ref: NonSend -- Bevy's non-Send resource parameter (bevy_ecs), not a file of this tree -->
<!-- lint-external-ref: NonSendMut -- Bevy's mutable non-Send resource parameter (bevy_ecs), not a file of this tree -->
<!-- lint-external-ref: App::insert_non_send -- a method of Bevy's App (bevy_app), not a file of this tree -->
<!-- lint-external-ref: App::run -- a method of Bevy's App (bevy_app), not a file of this tree -->
<!-- lint-external-ref: Plugin::build -- the method of Bevy's Plugin trait (bevy_app) that OgBrawlerPlugin implements -->
<!-- lint-external-ref: FixedUpdate -- Bevy's fixed-timestep schedule (bevy_app), not a file of this tree -->
<!-- lint-external-ref: DefaultPlugins -- Bevy's default plugin group (bevy_internal), not a file of this tree -->
<!-- lint-external-ref: TakeHighestAbsoluteValue -- Unreal Engine's Enhanced Input accumulation behaviour (InputAction.h), not a name of this tree -->
<!-- lint-external-ref: bevy_gilrs -- a Cargo feature of Bevy 0.19.1 (gilrs gamepad support), not a name of this tree -->
<!-- lint-external-ref: IsInputKeyDown -- Unreal Engine's APlayerController method, not a name of this tree -->
<!-- lint-external-ref: controlsHudUImpl::toggleLegend -- og-brawler-unreal's function (Source/OGBrawlerUnreal/ControlsHudUImpl.cpp at 62999cf), not a name of this tree -->
<!-- lint-external-ref: PerspectiveProjection::fov -- a field of Bevy's perspective projection (bevy_camera) -->
<!-- lint-external-ref: PerspectiveProjection::update -- a method of Bevy's perspective projection (bevy_camera) -->
<!-- lint-external-ref: TransformSystems::Propagate -- Bevy's transform-propagation system set (bevy_transform) -->
<!-- lint-external-ref: bevy_app -- a crate of Bevy 0.19.1 from crates.io (Cargo.lock), not a crate of this tree -->
<!-- lint-external-ref: bevy_ecs -- a crate of Bevy 0.19.1 from crates.io (Cargo.lock), not a crate of this tree -->
<!-- lint-external-ref: bevy_time -- a crate of Bevy 0.19.1 from crates.io (Cargo.lock), not a crate of this tree -->
<!-- lint-external-ref: bevy_math -- a crate of Bevy 0.19.1 from crates.io (Cargo.lock), not a crate of this tree -->
<!-- lint-external-ref: bevy_transform -- a crate of Bevy 0.19.1 from crates.io (Cargo.lock), not a crate of this tree -->
<!-- lint-external-ref: bevy_camera -- a crate of Bevy 0.19.1 from crates.io (Cargo.lock) and the bevy feature that builds it, not a crate of this tree -->
<!-- lint-external-ref: bevy_asset -- a crate of Bevy 0.19.1 from crates.io (Cargo.lock), not a crate of this tree -->
<!-- lint-external-ref: bevy_image -- a crate of Bevy 0.19.1 from crates.io (Cargo.lock), not a crate of this tree -->
<!-- lint-external-ref: bevy_mesh -- a crate of Bevy 0.19.1 from crates.io (Cargo.lock), not a crate of this tree -->
<!-- lint-external-ref: bevy_pbr -- a crate of Bevy 0.19.1 from crates.io (Cargo.lock) and the bevy feature that builds it, not a crate of this tree -->
<!-- lint-external-ref: bevy_winit -- a crate of Bevy 0.19.1 from crates.io (Cargo.lock) and the bevy feature that builds it, not a crate of this tree -->
<!-- lint-external-ref: bevy_render -- a crate of Bevy 0.19.1 from crates.io (Cargo.lock) and the bevy feature that builds it, not a crate of this tree -->
<!-- lint-external-ref: bevy_core_pipeline -- a crate of Bevy 0.19.1 from crates.io (Cargo.lock) and the bevy feature that builds it, not a crate of this tree -->
<!-- lint-external-ref: PerspectiveProjection::aspect_ratio -- a field of Bevy's perspective projection (bevy_camera) -->
<!-- lint-external-ref: bevy_window -- a crate of Bevy 0.19.1 from crates.io (Cargo.lock), not a crate of this tree -->
<!-- lint-external-ref: bevy_color -- a crate of Bevy 0.19.1 from crates.io (Cargo.lock), not a crate of this tree -->
<!-- lint-external-ref: multi_threaded -- a Cargo feature of the bevy crate, enabled in apps/standin/Cargo.toml; the lint does not index Cargo.toml -->
<!-- lint-external-ref: spawn_on_external -- a method of bevy_tasks 0.19.1's Scope, which bevy_ecs's multi-threaded executor calls; not in this tree -->
<!-- lint-external-ref: schedule/executor/multi_threaded.rs -- a source file of the bevy_ecs 0.19.1 crate from crates.io, not a file of this tree -->
<!-- lint-external-ref: should_exit -- App::should_exit, a method of bevy_app 0.19.1 that ScheduleRunnerPlugin calls; not in this tree -->

## 1. Bevy and its features

- **Version:** `bevy = "=0.19.1"`, the latest 0.19 patch release on crates.io on 2026-11-30 (0.19.0 was 2026-06-19,
  0.19.1 2026-08-13). D9 (amended 2026-11-30) pins the host game's minor version, 0.19. Licence: MIT OR Apache-2.0.
- **Features:** `default-features = false`, `std` and `bevy_camera`. The plugin needs `bevy_app`, `bevy_ecs`,
  `bevy_time`, `bevy_math` and `bevy_transform`, which `bevy` always builds, and `bevy_camera` for the camera lend (§8):
  its `Projection` holds the fov the lend writes. A host adds its own features (rendering, windows); Cargo unifies them.
- **`bevy_camera`'s footprint (task 24a):** a host with a `Camera3d` already builds it, so a host's build gains no
  package. Our headless builds do: the built set (`cargo tree -e normal,build`, Windows MSVC target) grows from 93 to
  155 packages for `bevy_og_brawler` and from 98 to 156 for `standin`, among them `bevy_asset`, `bevy_image`,
  `bevy_mesh`, `bevy_window`, `bevy_color`, `image` and `wgpu-types`. Every new package is under permissive terms: MIT,
  Apache-2.0, Zlib, MIT-0, BSD-2-Clause, BSD-3-Clause, CC0-1.0 or Unlicense, alone or as a choice. Task 16's windowed
  stand-in (`DefaultPlugins`) builds them anyway.
- **Task 16's features:** the plugin adds `bevy_asset`, `bevy_mesh` and `bevy_pbr` for `BrawlerRenderPlugin` (§11): the
  body and terrain meshes, `StandardMaterial` and the checker `Image`. A host that draws already builds them. The windowed
  stand-in adds `bevy_winit`, `bevy_window`, `bevy_render`, `bevy_core_pipeline` and `png` (the screenshots,
  `Standin-rationale.md` §9). Cargo.lock gained 73 packages; their licences are MIT, Apache-2.0, Zlib or 0BSD, alone or as
  a choice, Apache-2.0 WITH LLVM-exception as a choice beside MIT, and `dpi`'s Apache-2.0 AND MIT.
- **Task 17b's features:** `keyboard`, `mouse` and `gamepad`, bevy_input's features for `ButtonInput<KeyCode>`,
  `ButtonInput<MouseButton>`, `AccumulatedMouseMotion` and `Gamepad` (§12). They add no package. Real gamepads need
  gilrs, which Bevy's `bevy_gilrs` feature brings; the crate stays without it, so the host app decides (the lead's ruling
  on task 17b). `DeviceControlsPlugin` reads whatever `Gamepad` entities exist, none without gilrs, and the keyboard and
  the mouse work either way. The stand-in enables it (`Standin-rationale.md` §10).
- `apps/standin` pins the same `=0.19.1` and adds `multi_threaded`. Two different exact pins of one semver-compatible
  line cannot resolve, so a drift between the two files is a `cargo` resolution error, not a silent second copy.
- `log` 0.4.35 (MIT OR Apache-2.0) carries the plugin's own lines (§5).

## 2. The peer is a non-`Send` resource

- og-brawler's `Peer` is `!Send + !Sync` (`OgbCrates-rationale.md` §6): the C side's frame thread is the thread that
  created it. Bevy's `Resource` requires `Send + Sync`, so the peer cannot be stored as one; it lives in `BrawlerPeer`,
  inserted with `App::insert_non_send`. Bevy runs every system that takes `NonSend`/`NonSendMut` on the thread that runs
  the schedule: the multi-threaded executor spawns a non-`Send` system with `spawn_on_external`, on the main thread's
  executor (`bevy_ecs` 0.19.1, `schedule/executor/multi_threaded.rs`), and the single-threaded executor runs everything
  on that thread anyway.
- The peer is created in `Plugin::build`, which runs on the thread that builds the `App`. `App::run` runs the schedule on
  the same thread, so the creating thread and the frame thread are one. A host that builds the app on one thread and runs
  it on another gets `OGB_WRONG_THREAD` from the first frame, which the plugin records as the status error (§4).
- Bevy drops a non-`Send` resource with its `World`; `ScheduleRunnerPlugin`'s runner owns the `App` and drops it on the
  main thread when the loop ends, so `Peer`'s `Drop` (stop if running, destroy) runs on the frame thread.

## 3. The systems and their schedule

| Set | Schedule | System | What it does |
|---|---|---|---|
| `OgBrawlerSystems::Controls` | `PreUpdate`, after Bevy's `InputSystems`, before `Frame` | `read_devices`, `request_local_players` (`DeviceControlsPlugin` only) | Reads the keyboard, the mouse and the gamepads into `LocalControls`, and writes `RequestLocalPlayerJoin` or `RequestLocalPlayerLeave` when the add or remove key is pressed (§12, §9). |
| `OgBrawlerSystems::Frame` | `PreUpdate` | `drive_peer` | Sends this frame's `RequestLocalPlayerJoin` and `RequestLocalPlayerLeave` messages, joins first (§9). While the session runs on a client, posts each `Some` entry of `LocalScriptedInputs` with `set_scripted_input`, then each `Some` entry of `LocalControls` with `set_controls`. Then `frame(Time<Real>::delta())`. Then, until the session runs, `start_session` (a client's `NotReady` is retried next frame). Then reads `info()` and `counters()` into `PeerStatus`, and on a client `local_players()` into `LocalPlayers`. Then clears the scripted input of each index that was `Live` before the frame and is not after it (G-06). Then, on a client, `read_local_player_notice` reads `local_player_notice()` into `LocalPlayerNotice` (§9). |
| `OgBrawlerSystems::Camera` | `PreUpdate`, after `Frame`, before `Lend` | `drive_camera` | On a started client with `HostCameraLend` naming a perspective camera: sends `BrawlerCameraSettings` when it changed, then asks the peer for the client's camera (og-brawler's director, Solo or Shared) at the camera's aspect, keeps it in `BrawlerCameraView` and writes it into `LentCameraPose` (§11). |
| `OgBrawlerSystems::Lend` | `PreUpdate`, after `Frame` | `lend_host_camera` | While the session runs and the host names a perspective camera: writes `LentCameraPose` into its transform and fov, and writes `SessionEntered` and `SessionLeft` (§8). |
| `OgBrawlerSystems::Present` | `Update` | `present_brawlers` | Once started: `brawlers_into`; despawns the entity of every sim id that left, spawns one entity per new brawler with `Brawler`, a default `BrawlerPose` and, for a local one, `LocalBrawler`; then `poses_into` and writes each pose into its entity's `BrawlerPose`. |
| `OgBrawlerSystems::Stop` | `Last` | `stop_on_exit` | On any `AppExit` message, if the peer is opened or started: reads the counters, `stop()`, logs the stop line. |

- **Order in one frame:** an app writes `LocalScriptedInputs` in `First` (or in `PreUpdate` before `Frame`), the peer
  frames in `PreUpdate`, the lent camera pose is written right after it (§8), the entities and poses are current in
  `Update` after `Present` (with each brawler's `BrawlerPoseFrame`), and a stop requested in any schedule of the frame happens in `Last`, before
  `ScheduleRunnerPlugin` checks `should_exit`. This is design D3's schedule; Bevy's `FixedUpdate` is not used, because
  the tick driver owns the 60 Hz step.
- **New sim ids** are spawned in the order `ogb_peer_brawlers` lists them; an id is never reused by the authority
  (og-brawler's roster), so a despawn followed by a spawn is always a new brawler.
- **The entities are the plugin's:** `BrawlerEntities` maps sim id to entity. A host adds its own components to them
  (task 16's transform and model); it must not despawn them, or the next `Present` pass despawns nothing and the id
  keeps a dead entity.
- **`Time<Real>`,** not the default virtual time: the delta is the host's frame period. `Time<Virtual>` can be paused or
  scaled and clamps its delta to 250 ms (`Time::<Virtual>::DEFAULT_MAX_DELTA`). Today the value does not reach the
  step: og-sim-host's Std port drives `SimulationTickDriver` with `timeBase=monotonic` (the `[SimHost.Frame]` line), whose
  `startFrame` reads its own clock and ignores the delta (`SimulationTickDriver.h`, `startFrame`). It would matter under
  the frame-delta time base.

## 4. Errors and `PeerStatus`

- `PeerStatus` (a normal resource, readable from any system) holds the role, phase, link state, disconnect reason, bound
  port, own sim id, counters and **the first error**. `NotReady` from a client's `start_session` is not an error.
- A failed create or open (for example `OpenFailed` on a port in use) inserts no `BrawlerPeer`; every plugin system then
  returns at once, and `PeerStatus::error` says why. The app decides what to do; the stand-in exits (Standin-rationale §4).
- Every error is logged once, as `[OgBevy.Error] <call> returned <error>`, at the first occurrence; later ones of any
  kind are not logged, because a broken peer returns the same error every frame.

## 5. The log lines

The plugin logs at `Info` (one line at `Warn`) on target `bevy_og_brawler` (`LOG_TARGET`). The C++ side's lines arrive
on `og_brawler::cpp` through og-brawler's sink, drained by each peer call (`OgbCrates-rationale.md` §5). The scenario's
checks key on these:

| Line | When |
|---|---|
| `[OgBevy.Peer] opened role=<Role> port=<P>` | `Plugin::build`, after `open` |
| `[OgBevy.Peer] session started role=<Role> port=<P> own_sim_id=<N>` | the frame whose `start_session` succeeded; the start-up tags come between `opened` and this line |
| `[OgBevy.Brawler] spawned sim_id=<N> local=<0/1> local_index=<i/none>` | `Present`, a new brawler |
| `[OgBevy.Brawler] despawned sim_id=<N>` | `Present`, a brawler left |
| `[OgBevy.Brawler] listed sim_id=<N> local_index=<i/none> kept local_index=<i/none>` | `Present`, the first frame the listing of a spawned brawler differs from its spawn's tags (§9); not an error |
| `[OgBevy.LocalPlayer] request op=<Join/Leave> index=<i>` | `Frame`, a request message sent |
| `[OgBevy.LocalPlayer] request op=<Join/Leave> not sent: <error>` | `Frame`, at `Warn`: the ABI refused the request (`LocalPlayerLimit`, `NoLocalPlayer`, `NotConnected`, `BadState`, `WrongRole`), or the peer is not running; not a status error |
| `[OgBevy.LocalPlayer] index=<i> state=<State> sim_id=<N> refusal=<Refusal/none> serial=<n>` | `Frame`, a client, each index whose entry changed (all four on the first read) |
| `[OgBevy.LocalPlayer] index=<i> left Live: its scripted input is cleared` | `Frame`, an index left `Live` with a scripted input set (G-06) |
| `[LocalPlayer.Notice] <text>` | `Frame`, a client, the first frame a notice text shows, and again only after it changed or went away (§9) |
| `[OgBevy.LocalCoopKeys] add=<KeyCode> remove=<KeyCode>` | `DeviceControlsPlugin::build` |
| `[OgBevy.LocalCoopKeys] <why>` | `DeviceControlsPlugin::build`, at `Error`, before it panics: og-brawler's key names could not be read, or one has no `LOCAL_COOP_KEY_TABLE` entry (§12) |
| `[OgBevy.Peer] stopped role=<Role> result=<ok/error> frames=… registered=… refusals=… joined=… left=… stalls=… skips=… hard_resyncs=…` | `Last`, on `AppExit` |
| `[OgBevy.Error] <call> returned <error>` | §4 |
| `[OgBevy.CameraLend] entered camera=<entity>` | `Lend`, the lend began (§8) |
| `[OgBevy.CameraLend] left camera=<entity>` | `Lend`, the lend ended |
| `[OgBevy.CameraLend] refused camera=<entity> reason=…` | `Lend`, a named camera without a perspective projection; `Warn`, once per named entity |

## 6. What version 0 leaves for later tasks

- **Input:** only scripted input (`LocalScriptedInputs`, indexed by local player, `MAX_LOCAL_PLAYERS` = 4; since task 54
  the C ABI takes indices 0 to 3 and drops, and counts, an index whose local player is not live). Task 17b adds the
  controls path (`LocalControls`, `ogb_peer_set_controls`) beside it (§12).
- **Presentation:** `BrawlerPose` holds the f32 local position, the rotation and the f64 world position; the world
  position is local + the anchor (`Peer::anchor`), added in f64 by the C ABI (`OgbWorld-rationale.md` §12). Since task 16
  `BrawlerPoseFrame` holds og-brawler's pose frame, and `BrawlerRenderPlugin` draws it (§11).
- **Co-op:** task 55 added the local-player set, the entity marks and the two request messages (§9). Task 57 added
  the keys that send the messages, the device rule, the director camera and the notice resource (§9, §11, §12).
- **Resim and correction counters:** the C ABI v0 has none (task 4's A5); the scenario reads them from the logs.

## 7. Tests

**The call order inside `Frame`** (`src/lib.rs`, unit tests). `drive_peer` hands the peer to `drive`, which is generic
over the private trait `FrameDoor` (`local_player_request`, `set_scripted_input`, `frame`, `start_session`, `info`,
`counters`, `local_players`; `Peer` implements it by forwarding). The order is one system's code, invisible to any probe
system, so four unit tests drive a recording fake and pin the call sequence:
- `a_started_client_posts_every_local_input_before_its_frame_and_starts_nothing`: inputs at indices 0 and 2 →
  `input 0`, `input 2`, `frame`, `local_players`.
- `an_opened_client_frames_then_starts_and_posts_no_input_until_started`: not ready → `frame`, `start`,
  `local_players`; ready → the same, and the status is `Started`; the next call → `input 0`, `frame`, `local_players`.
- `an_authority_posts_no_input_and_a_stopped_peer_is_not_driven`: an authority → `frame` only (no `local_players`: the
  fake answers `WrongRole`, and the status stays clean); a stopped peer, even with a join request → no call.
- `requests_go_out_before_the_frame_and_the_local_players_are_read_after_it` (task 55): a join and a leave with inputs
  at 0 and 1 → `request Join`, `request Leave`, `input 0`, `input 1`, `frame`, `local_players`; the fake refuses the
  leave (`NoLocalPlayer`) and the status has no error; `LocalPlayers` then holds what the fake lists.

**The spawn-time tags** (`src/lib.rs`, task 55): `an_entity_keeps_the_tags_of_its_spawn_while_the_listing_flickers_until_its_despawn`
runs `sync_brawlers` in a bare `App` over four listings: 1 local 0, 4 local 1, 2 remote; then 4 listed remote; then 4
local again and 2 local 3; then 4 gone. Every entity keeps its spawn's `Brawler` and `LocalBrawler` through the second
and third listings, 4's entity is despawned in the fourth, and the noted flag is set for 2 (listed otherwise) and not for 1.
`a_listing_that_differs_from_the_spawn_keeps_the_spawn_tag_and_is_noted_once` checks `note_listed_otherwise` alone.

**The schedule placement** (`tests/plugin.rs`, `frame_runs_in_pre_update_present_in_update_and_stop_in_last`): a client
app joined to an authority on a second thread, with probe systems around the plugin's sets:
- in `PreUpdate`, one `.before(Frame)` marks `counters.frames` and one `.after(Frame)` asserts it advanced by exactly one,
  in every driven update (at least 20);
- in `Update`, one `.before(Present)` sees a brawler the peer lists without its entity at least once (the client's own,
  registered by the start in `PreUpdate`), and one `.after(Present)` never does;
- an `AppExit` written in `Update`: a `PostUpdate` probe still sees `Started`, and after that one update the phase is
  `Stopped`, so the stop ran in `Last`.

Moving `Frame` to `PostUpdate`, `Present` to `PostUpdate`, or the stop to `First` fails it (the review's mutants R1–R3,
task 6 rework 1); moving the input after the frame, or the start before it, fails the unit tests.

**The session cases** run one at a time under a static mutex, each with its own `App` of `MinimalPlugins` plus the
plugin, updated by hand every 10 ms on real loopback UDP:
- `an_authority_app_starts_frames_and_stops_on_app_exit`: the peer resource exists and is opened after `build`; the
  session starts; after 1 s at least 50 frames; no brawler; an `AppExit` stops it (phase `Stopped`, no error), with one
  `session started` and one `stopped … result=ok` line.
- `a_failed_open_is_the_status_error_and_no_peer_resource`: a second authority on a bound port has no `BrawlerPeer` and
  the status error `OpenFailed`; it stays `Created`.
- `a_client_app_drives_its_own_brawler_and_the_authority_sees_it_come_and_go`: an authority app on a second thread and a
  client app. The client starts, is connected and knows its sim id; its entity is local with local index 0 and its pose
  reaches the spawn point (3, 1.2, −3) within 0.05 m; 1.5 s of scripted input walking +x moves it more than 0.5 m in x
  and less than 0.05 m in z, with world equal to local; the entity stays the same one. On the authority the same sim id
  was spawned not local with no index, and after the client's exit it is despawned (one join, one leave, no brawler).

**Local co-op** (`tests/local_coop.rs`, task 55), loopback UDP as above, one at a time:
- `a_second_local_player_joins_walks_on_its_own_input_and_leaves_and_no_entity_changes_its_tags`: an authority app on a
  second thread with two spawn points, and a client app.
  - Once the client's player 0 has its `LocalBrawler { 0 }` entity and stands at its spawn point, the test writes
    `RequestLocalPlayerJoin`. Index 1 goes `Live` with a new sim id, which is the sim id of the entity with
    `LocalBrawler { 1 }`.
  - Its pose settles 1 to 2 m from the primary, at rest height. 1.5 s of input at index 1 walking +z moves it more than
    0.5 m in z, while the primary, given no input, moves less than 0.05 m.
  - `RequestLocalPlayerLeave` makes index 1 `Absent` and despawns its entity.
  - Every entity seen after any update kept one set of tags (`Brawler`'s fields and `LocalBrawler`'s index). The
    joiner's were `local`, index 1, `LocalBrawler { 1 }`, and index 1's states ran `Absent`, `Requested`, `Live`, …,
    `Absent`.
  - The authority listed the joiner as remote with no index. There was one join request line, one leave request line
    and one spawn line `local=1 local_index=1` for it. Neither app has a status error.
- `a_request_on_an_authority_is_logged_and_is_not_a_peer_error`: a started authority given both messages logs both as
  `not sent`, keeps no status error and an empty `LocalPlayers`.

**Seen failing (task 55's mutants;** each restored sha256-equal, then the clean suites pass**):**

| Mutant | Fails |
|---|---|
| the branch for a spawned brawler retags it from the listing | `an_entity_keeps_the_tags_of_its_spawn_…` |
| `LocalBrawler` never inserted | `an_entity_keeps_the_tags_of_its_spawn_…` |
| `local_players` read before the frame | the four call-order tests |
| the requests dropped | `requests_go_out_before_the_frame_…` |
| the requests sent after the frame | `requests_go_out_before_the_frame_…` |
| a refused request is a failure (a panic) | `requests_go_out_before_the_frame_…` |

**The camera lend** (`tests/camera_lend.rs`, task 24a). The host app is `MinimalPlugins`, `CameraLendPlugin`, one
`Camera3d` with a perspective `Projection`, and two host systems in `Update` that use the camera as the only one. The
host camera has a scale of (1.5, 0.5, 2), and near 0.25, far 750, aspect ratio 1.6 and a near clip plane at 0.25, none of
them Bevy's defaults, so a lend that resets or writes any of them is seen. The two host systems are:
`place_host_camera` (`single_mut()`, gated with `.run_if(camera_free)`, places a new pose each run and counts its runs)
and `read_host_camera` (`single()`, ordered `.after(place_host_camera)`, not gated, records the pose it sees). Both
return `Result`, so a failed `single()` panics through Bevy's default error handler. Five cases set `PeerStatus` by hand
(its fields are public), so they need no network:
- `the_lend_drives_the_host_camera_gates_its_placement_and_hands_back_the_last_pose`: three frames before the session,
  the host places its camera; then five lent frames with a new `LentCameraPose` each: the placement count stays, the
  reader sees each lent pose in its own frame (translation, rotation and fov), one `SessionEntered` carries the host's
  last pose, the camera's scale, near, far, aspect ratio and near clip plane are still the host's in every lent frame,
  and the app holds one `Camera3d`. The status goes `Stopped` while the requested pose changes again: one `SessionLeft`
  carries the last **written** pose, not the newer request; the placement runs in that same frame and the next, the
  reader sees the host's poses, and the five values are still the host's.
- `the_fixed_test_pose_is_the_default_and_the_host_may_give_its_own`: the default is the fixed pose (looking at
  (0, 1, 0) within 1e-6), the reader sees it, then a pose the host sets.
- `the_lend_ends_when_the_host_takes_its_camera_back_or_the_camera_is_gone`: removing `HostCameraLend` writes
  `SessionLeft` and the placement resumes; inserting it again writes a second `SessionEntered` with the host's pose;
  despawning the camera (the host spawns a replacement) writes a second `SessionLeft` with the last pose.
- `a_camera_without_a_perspective_projection_is_refused_and_left_alone`: an orthographic camera is never lent, its
  transform and projection stay the host's.
- `the_lend_writes_in_pre_update_after_frame_so_every_update_system_sees_it` (the schedule placement): a system in
  `First` sets a new pose each frame, and a stand-in system in the `Frame` set starts the session at frame 3. A
  `PreUpdate` probe `.after(Lend)` sees the current frame's pose from frame 3 on and `SessionEntered` exactly in frame 3;
  a probe `.before(Lend)` sees the previous frame's; the reader in `Update` sees every lent pose in its own frame.

Two cases add `OgBrawlerPlugin` (an authority on loopback UDP):
- `an_authority_session_lends_the_host_camera_until_it_stops` runs a real session in the host app. The camera is lent in
  the same update in which the session starts; for 20 more frames the placement does not run, and the reader then sees
  the fixed pose; the five host values are kept. An `AppExit` stops the session in `Last`, and the next update writes
  `SessionLeft` with the fixed pose and runs the placement again, the five values still the host's.
- `the_lend_plugin_installs_once_beside_og_brawler_plugin_in_either_order`: apps with `OgBrawlerPlugin` alone, with
  `CameraLendPlugin` added before it, and with `CameraLendPlugin` added after it build without a panic, have the same
  number of `PreUpdate` systems (the lend system once), hold `CameraLendState`, and update and stop. `CameraLendPlugin`
  alone has exactly one `PreUpdate` system more than an app without it, so the count sees the lend system.

**Seen failing** (task 24a's notes; each mutant restored sha256-equal, then the clean suite, clippy and fmt pass):

| Mutant | Fails |
|---|---|
| the lend spawns a second `Camera3d` when it begins | five cases: `single()` finds multiple entities, in a host system ("Multiple entities fit the query", four cases) or in the schedule case's probe |
| `camera_free` always true (no gate) | five cases: the host's placement ran while lent and overwrote the lent pose |
| `SessionLeft` carries the requested pose, not the last written | the first case |
| `SessionEntered` carries the lent pose, not the host's | the first and third cases |
| the fov not written | five cases |
| the lend does not end when the session stops | the first, the schedule and the session cases |
| `Lend` in `Update`, or in `PostUpdate` | six cases each, the schedule case among them |
| `Lend` before `Frame` | the schedule case (`SessionEntered` in frame 4) and the session case (not lent in the start's update) |
| `OgBrawlerPlugin` does not install the lend | the session and the plugin-order cases |
| the transform replaced by translation and rotation (scale reset), or a scale written | the first and the session cases (scale (1, 1, 1) or (2, 2, 2)) |
| the perspective replaced by `{ fov, ..default() }`, or near and far written | the first and the session cases (near, far, aspect, clip plane) |
| the refusal check `unwrap`s a missing entity | the third case (a panic on the despawned camera) |
| round 1's plugin wiring: `OgBrawlerPlugin` adds `CameraLendPlugin` unless already added | the plugin-order case: "plugin was already added in application" when `CameraLendPlugin` comes second |
| `install` without its once-guard | the plugin-order case: 4 `PreUpdate` systems with the lend added first, 3 with `OgBrawlerPlugin` alone |

## 8. The camera lend (task 24a)

A host game may own exactly one camera, which many of its systems read as the only one (`Query::single`). So the plugin
never spawns a camera. While a session runs, it drives the host's own camera entity, and gives it back when the session
ends. This part is generic: Backlog task 24 wires it to one host, and task 48's camera director supplies the poses.

| Item | Kind | What it is |
|---|---|---|
| `HostCameraLend { camera }` | resource, inserted by the host | names the camera entity to lend; removing it takes the camera back |
| `LentCameraPose(LentPose)` | resource | the pose the lend writes every frame: `LentPose::fixed_test()` by default, or one the host sets; later task 48's director writes it |
| `LentPose { translation, rotation, fov }` | value | the eye's translation and rotation in the camera's parent space; `fov` is **vertical**, in radians, as Bevy's `PerspectiveProjection::fov` |
| `CameraLendState` | resource | `is_lent()`, `camera()`, and `last_pose()` while lent |
| `camera_free`, `camera_lent` | run conditions over `CameraLendState` | a host gates its own camera systems with `.run_if(camera_free)` |
| `SessionEntered { camera, host_pose }` | message | written in the frame of the first lent write; `host_pose` is the camera's pose just before it |
| `SessionLeft { camera, final_pose }` | message | written in the first frame the camera is the host's again; `final_pose` is the last pose the lend wrote, so the host can resume its view from it |
| `CameraLendPlugin` | plugin | adds the above and the `Lend` system once; `OgBrawlerPlugin` installs the same, so a host may add `CameraLendPlugin` before it, after it, or alone (with a `PeerStatus` of its own) |

- **The fixed test pose:** the eye at (0, 8, 12) looking at (0, 1, 0) with Bevy's up axis, a vertical fov of π/4 (Bevy's
  own default fov). Since task 16, a client's `Camera` set overwrites it with its camera once the peer presents a
  local brawler (§11); until then, and on the authority, the lend writes this pose. Since task 57 that camera is
  og-brawler's director (task 48's), Solo or Shared.
- **When the camera is lent:** `PeerStatus::started()` is true, and `HostCameraLend` names an entity with a `Transform`
  and a `Projection::Perspective`. The lend ends in the first `Lend` pass where any of these no longer holds: the session
  stopped (the `AppExit` stop in `Last`, so `SessionLeft` comes in the next frame's `PreUpdate`, if the app runs one), the
  host removed `HostCameraLend` or named another entity, the entity was despawned, or its projection changed.
- **A named camera that is not perspective is refused:** it is not touched, and the plugin logs one warning per named
  entity. The lend writes a fov, which only a perspective projection has.
- **What it writes:** `Transform::translation` and `Transform::rotation` (the scale is left alone), and
  `PerspectiveProjection::fov`. The aspect ratio, near and far planes stay the host's; Bevy sets the aspect ratio from the
  viewport (`PerspectiveProjection::update`). The written transform is the entity's local one: for a camera with a parent
  (a floating-origin rig, for example), the pose must be given in the parent's space. The tests pin that nothing else is
  written (§7): the host camera's scale, near and far planes, aspect ratio and near clip plane stay its own.
- **Installed once, in either order:** `CameraLendPlugin` and `OgBrawlerPlugin` both call one private install, which
  inserts a private marker resource and returns at once if it is there. So the lend system is added once whichever plugin
  comes first. `OgBrawlerPlugin` does not add `CameraLendPlugin` as a plugin: Bevy refuses a unique plugin added twice
  ("plugin was already added in application", `bevy_app` 0.19.1 `plugin.rs`), which a host adding `CameraLendPlugin`
  after `OgBrawlerPlugin` would then hit. Adding `CameraLendPlugin` itself twice is Bevy's error, as for any unique
  plugin.
- **It does not restore the host's pose** when the lend ends. `SessionEntered` carries the pose before the lend and
  `SessionLeft` the last lent pose; the host's own camera systems run again from the frame of `SessionLeft` and place the
  camera as they choose.
- **Messages, not observer events:** Bevy 0.19 calls a buffered, reader-polled type a `Message` (`add_message`,
  `MessageReader`); its `Event` is the observer-triggered kind. The Backlog's "events" are messages here, like `AppExit`.
  Their names are the Backlog's, though they mark the lend's start and end, which the session's start and stop drive.

**The schedule placement.** `OgBrawlerSystems::Lend` runs in `PreUpdate`, after `OgBrawlerSystems::Frame`:
- **After `Frame`:** the pose follows the peer's frame (task 16 has the C ABI run the camera behaviour on the frame
  thread, in or beside `ogb_peer_frame`), and the lend begins in the same frame as the session: `Frame` sets the status to
  started, and `Lend` reads it in the same `PreUpdate`.
- **In `PreUpdate`:** every system in `Update` and later sees the lent pose in the same frame, whatever its order against
  the plugin's sets. That includes a host system ordered `.after` the host's own camera placement: the placement is gated
  while lent, and the camera already holds the lent pose. The gate itself changes in `PreUpdate`, so the host's camera
  system is skipped from the first lent frame and runs again in the frame of `SessionLeft`.
- **The rendered view follows in the same frame:** Bevy propagates transforms in `PostUpdate`
  (`TransformSystems::Propagate`), after the lend wrote the local transform.
- A host system in `First` or in `PreUpdate` that must see the current frame's pose orders itself
  `.after(OgBrawlerSystems::Lend)`.

## 9. Local co-op (task 55)

Design §6.6, the headless part. Everything runs on Bevy's main thread: the systems that call the peer take
`NonSendMut<BrawlerPeer>` (§2).

| Item | Kind | What it is |
|---|---|---|
| `LocalPlayers` | resource | `ogb_peer_local_players` as of the last frame: one `LocalPlayer` per index (state, sim id, last refusal, refusal serial), by index. Refreshed in `Frame`, after `frame` and the start, so `Update` systems see this frame's states. Empty on an authority, and on a client until its first frame. `get(i)`, `iter()`, `live()` |
| `LocalBrawler { local_index }` | component | on a client's local brawler entities, from its spawn to its despawn; the index is 0 to 3 |
| `RequestLocalPlayerJoin` | message | `Peer::local_player_join`: the lowest index not yet wanted |
| `RequestLocalPlayerLeave` | message | `Peer::local_player_leave`: the highest wanted index, never 0 |

- **Messages, not observers.** Bevy 0.19's buffered events are `Message`s (`#[derive(Message)]`, `MessageWriter`,
  `MessageReader`); its `Event` is the observer kind, which runs at the trigger, not in the plugin's system. A host's menu
  or key system writes a message in any schedule before `PreUpdate`'s `Frame` and the request goes out that frame;
  one written later goes out in the next frame. `drive_peer` reads every message each frame, also while the peer is
  missing, so none piles up.
- **The order inside `Frame`:** requests (all joins, then all leaves), inputs, `frame`, `start_session` until started,
  `info` and `counters`, then `local_players` on a client. A request is sent before the frame so the frame's og-net
  service carries it; the states are read after it so they include what the frame took in (§7 pins the order).
- **A refused request is not a peer error.** The ABI's refusals of a request (`LocalPlayerLimit` at four players,
  `NoLocalPlayer` with only player 0, `NotConnected`, `BadState`, `WrongRole` on an authority) are logged at `Warn` and
  leave `PeerStatus::error` empty: a key press must not stop the app. The server's refusals arrive later, as
  `last_refusal` and `refusal_serial` in `LocalPlayers`.
- **Input** for index *i* is `LocalScriptedInputs.players[i]`, as before; the C ABI drops and counts input for an index
  that is not live (`local_inputs_dropped`), so a host may post it before the join is granted.
- **A leave clears the input** (task 57, G-06): `drive_peer` sets `LocalScriptedInputs.players[i]` to `None` for an index
  that was `Live` before the frame and is not after it, and `read_devices` gives a non-`Live` index no controls (§12).
  The C ABI clears its copies too (`OgbCapi-rationale.md` §11). So a re-join at that index starts with no input.
- **The keys** (task 57): `DeviceControlsPlugin` turns og-brawler's two key names, `Peer::local_coop_key_names()`
  (`Tab` and `End`), into Bevy keys through `LOCAL_COOP_KEY_TABLE`, and `request_local_players` writes one
  `RequestLocalPlayerJoin` per press of the add key and one `RequestLocalPlayerLeave` per press of the remove key
  (`just_pressed`), in `Controls`, so the request goes out in the same frame (§12).
- **The notice** (task 57): `LocalPlayerNotice { text }` (resource) holds `local_player_notice()` as of the last frame,
  read after `drive_peer` on a client that is opened or started: og-brawler's local-player limit text, or the
  session-full text, for 4 s after its cause. A new text is logged once, as `[LocalPlayer.Notice] <text>`; the same text
  again is not logged, and a press of the add key at the limit while it shows renews it without a new line. A HUD
  (task 37) draws `text`.

**The tags are the spawn's (G-01).** `ogb_peer_brawlers` gives a client's brawler `is_local` and `local_index` from the
C ABI's map of the roster's local entries (`localIndexOf`), which `serviceClientFrame` refreshes after og-sim-host's
frame. A roster Remove reaches the two in different places: og-sim-host's frame polls the prediction lifecycle's
`RosterRemoved` outcome and unregisters the brawler, and the map reads the link's roster later in the same frame. If the
step thread applies the Remove between those two reads, the map has dropped the brawler while the host still lists it,
and for that frame it is listed with `is_local=0`. Task 54's review flagged this (O3), unverified.
- **Measured (task 55):** no listing differed from its spawn's tags in 20 runs of the plugin's co-op test, nor in five
  scenario runs (the `[OgBevy.Brawler] listed` line, §5, counts it). The window is the gap between two calls on the
  frame thread, so it is rare, but nothing orders the step thread against it.
- **What is stable** is the first listing: a brawler is listed once it is registered, and `serviceClientFrame` lists the
  roster before it asks the host to register (`listLocalPlayers`, then `adoptRoster`), so a local brawler's first
  listing carries its index. `sync_brawlers` tags at the spawn and never again; a later listing that differs is logged
  once per entity and changes nothing.

**A new local brawler's first poses** (task 55, measured before task 76d): a client presented a brawler it had just
registered at (0, 0.06, 0) and rising, until the authority's first correction moved it, interpolated, to the
authority's pose; for the joiner that took 5 to 10 frames in 20 runs.
- Since task 76d a client starts each brawler at the authority's position (`startClientsAtAuthority`,
  `OgbWorld-rationale.md` §13), so its first presented pose is at its seat.
- That matters to task 57's director, which lists a local brawler from its first presented pose: the frame the camera
  turns Shared, the joiner is already beside its primary. The windowed session checks it, and the control without
  `startClientsAtAuthority()` fails the check (`impl` notes of task 57).

## 10. Streamed terrain (task 11)

- **`BrawlerTerrain`** is the host's terrain provider, inserted as a non-`Send` resource (`App::insert_non_send`), since a
  provider with a worker thread holds a channel receiver. Without it the plugin streams nothing and the peer's world, if it
  has one, never starts (`OGB_NOT_READY`).
- **The system** `stream_terrain` runs in `OgBrawlerSystems::Frame`, chained before `drive_peer`, on an opened or started
  peer. It reads the chunks the peer released during its last frame and forgets them; reads the chunks it wants and
  requests each one not yet requested from the provider; then polls the provider until it is empty and offers every chunk.
  So a chunk offered in a frame is in that frame's plan.
- **Requested once:** a chunk stays requested until the peer releases it or refuses it with `NotWanted`; either makes it
  requestable again. A provider that refuses a rectangle (`RequestError`), or an offer refused otherwise, is the system's
  error: `PeerStatus::error` takes it.
- **Tests** (`src/terrain.rs`, a fake peer door over `FlatTerrain`): a wanted chunk is requested once and offered when
  ready, and requested again once released; a chunk refused with `NotWanted` is requestable again; a refused offer and a
  refused rectangle are the system's errors. The terrain_walk scenario drives it end to end (`Scenario-rationale.md` §8).

## 11. Drawing and the camera (tasks 16 and 57)

**The camera (`src/camera.rs`).** The plugin still never spawns a camera (§8): the host spawns its `Camera3d` and names it
in `HostCameraLend`. `drive_camera`, in `OgBrawlerSystems::Camera` (between `Frame` and `Lend`), runs on a started client
and asks the peer for its camera at the named camera's `PerspectiveProjection::aspect_ratio`. The C ABI runs
og-brawler's camera director on the frame thread (`OgbCamera-rationale.md`), as Unreal's camera controller does, and
returns the eye, its rotation and the vertical fov; `drive_camera` writes them into `LentCameraPose`, which the lend
applies in the same `PreUpdate`.
- **`BrawlerCameraSettings`** (resource, default `CameraSettings::default()`): a change reaches the peer before its next
  camera and reseeds it. **`BrawlerCameraView`** (resource): the view solved this frame (`None` until a local brawler is
  presented) and the aspect it was solved at.
- **Solo and Shared** (task 57): `CameraView::mode` is `Solo` while one local brawler is presented and `Shared` while
  two or more are; `reseeded` marks the frame a Shared → Solo turn re-seeds the solo camera at the iso rotation, and
  `blending` the 0.25 s blend between the two. One viewport: the host asks with local index 0, and every index gets
  the same view.
- **The fov:** Bevy's `fov` is vertical, Unreal's `FieldOfView` horizontal; the C ABI converts (`OgbCamera-rationale.md`
  §3). The test `at_sixteen_by_nine_the_lent_frustums_horizontal_angle_is_unreals_field_of_view` (`tests/camera.rs`)
  reads the lent camera's clip matrix at 16:9 and finds its horizontal angle within 0.01° of Unreal's 65.81°.
  **Seen failing:** with the C ABI writing the horizontal angle as the vertical one, the frustum spans 98.00°.

**Drawing (`src/render.rs`, `BrawlerRenderPlugin`).** A host adds it beside `OgBrawlerPlugin`; it needs Bevy's asset,
mesh and PBR plugins (a host that draws has them; the unit tests add `AssetPlugin` and the three asset types).
- **Made once, at startup:** one body `Mesh` from og-brawler's `humanoid_model` (positions, normals, uvs, tangents,
  indices), ten `StandardMaterial`s from `palette`'s linear tints (roughness 0.7), and two terrain materials sharing a
  2×2-texel checker `Image` with nearest filtering and a repeating address mode. `BrawlerRenderAssets` holds them.
- **Brawlers:** `dress_brawlers` gives each presented brawler, once, the body `Mesh3d`, its tint's material (the tint
  index modulo ten), a `Transform` and `Visibility` (Bevy's `Mesh3d` requires only `Transform`, and an entity without
  `Visibility` is never drawn). `place_brawlers` writes, every frame, translation = root + `root_to_model` and rotation =
  the facing, and hides a brawler the peer did not present this frame (G-02).
- **Terrain:** `BrawlerTerrain` (§10) keeps a render queue once the plugin asks for it: each accepted chunk and each
  released coordinate. `mesh_terrain` drains it in `Update`: a chunk's mesh entity is despawned on release and replaced
  when the chunk is accepted again. `terrain_mesh` builds the mesh from the chunk's samples relative to the anchor: the
  chunk's corner is the world corner minus the anchor, subtracted in f64, and the vertices are relative to the corner
  (as `OgbWorld-rationale.md` §12 does for the bodies). Normals come from the samples by central differences, one-sided
  at the chunk's edges. A cell with a hole sample loses the triangles that touch it. The uvs are world metres over two
  one-metre checker squares, offset by the corner's phase, so the checker is continuous across chunks; the two
  materials alternate by chunk parity (cx + cz), so chunk edges show.
- **No per-frame mesh writes:** `brawlers_move_every_frame_and_the_body_mesh_is_written_once` (no peer: three presented
  brawler entities) moves every brawler in each of 60 frames: each ends at its last root plus `root_to_model` with the
  body mesh, `AssetEvent<Mesh>` shows one `Added` (the body) and no `Modified`, and `Assets<Mesh>` holds one mesh.
  **Seen failing:** G-02's mutant, `61 mesh writes` (one per update).
- **`a_terrain_chunk_mesh_faces_up_with_the_samples_normals_relative_to_the_anchor`:** a 4×4-cell ramp chunk at an
  anchor: the corner, the positions, every normal and every triangle's face equal the ramp's, and the uvs start at the
  corner's phase.

## 12. The devices (task 17b)

`LocalControls` holds one `Option<og_brawler::Controls>` per local index. `drive_peer` posts each `Some` entry with
`set_controls` before the frame, on a started client, as it posts `LocalScriptedInputs`. A brawler driven by controls
ignores its scripted input from then on (`OgbCapi-guards.md` G-19), so a host chooses one of the two per player.

`DeviceControlsPlugin` fills `LocalControls` from Bevy's devices in `OgBrawlerSystems::Controls`, which both plugins
order after Bevy's `InputSystems` (so `ButtonInput`, `AccumulatedMouseMotion` and `Gamepad` hold this frame's events; the
reader orders itself, so an app without `OgBrawlerPlugin` reads this frame's devices too) and `OgBrawlerPlugin` orders
before `Frame` (so the peer frame of the same update posts them). It is a separate plugin because a host that drives
its players by script must not have idle devices take them over.

**The map** (`controls.rs`'s constants; the user may change it). Since task 37b's rework (the lead's ruling of
2026-12-03) Bevy binds og-brawler's own keys wherever the controls HUD names one, because the HUD's key texts come from
og-brawler's default mapping context (`OgbHud-rationale.md` §2): the scheme keys are 7, 8, 9 and 0 (they were 1 to 4,
the Backlog's keys) and H and the gamepad's View button toggle the legend.

| Action | Unreal (og-brawler's `GameInputMapping.cpp`) | Bevy, local index 0 | Bevy, gamepad k → local index k |
|---|---|---|---|
| Move | WASD, D-pad | `KeyW`, `KeyS`, `KeyA`, `KeyD` | `DPadUp`, `DPadDown`, `DPadLeft`, `DPadRight` |
| MoveStick | left stick | — | left stick |
| Aim | right stick | — | right stick |
| Look | mouse XY | `AccumulatedMouseMotion` | — |
| LeftAttack | left mouse button, RB | `MouseButton::Left` | `RightTrigger` (RB) |
| RightAttack | right mouse button, RT | `MouseButton::Right` | `RightTrigger2` (RT) |
| HoldGuard | Left Shift, LB | `ShiftLeft` | `LeftTrigger` (LB) |
| BlockLook (toggle) | 5, Y | `Digit5` | `North` (Y) |
| Schemes | 7, 8, 9, 0 | `Digit7`, `Digit8`, `Digit9`, `Digit0` | — |
| ToggleControlsLegend (toggle) | H, View | `KeyH` | `Select` (View) |
| Cursor | the mouse position, primary player | the last `CursorMoved` in the primary window | — |

- **Gamepads** are numbered in connection order (task 57, G-05): `GamepadConnectionOrder` (resource) appends a pad at
  its `GamepadConnectionEvent` and drops it at its disconnect; a pad never seen connecting follows, by entity. Gamepad 0
  also drives index 0, as Unreal gives controller 0 to the first player. An index above 0 gets controls only while
  `LocalPlayers` says it is live, so a pad whose player is not live sends nothing (the C ABI would drop and count each
  post), and a re-join starts from the pad's present state.
- **The move keys** combine the keys and the D-pad per axis by the larger absolute value, Enhanced Input's default
  `TakeHighestAbsoluteValue` (G-03). `dpad_held` is any D-pad button held, Unreal's `IsInputKeyDown` test.
- **Edges:** the block-look toggle, the scheme keys and the legend toggle are `just_pressed`; everything else is held.
- **The legend toggle** (task 37b): `LEGEND_KEY` (index 0) and `GAMEPAD_LEGEND_BUTTON` (the index's gamepad) send one
  `ToggleControlsLegend` message per press of a live index, as Unreal's input component calls
  `controlsHudUImpl::toggleLegend` once per Started edge of any local player's `ToggleControlsLegend` action. The
  legend is one flag for the app, as Unreal's console variable is; `BrawlerHudPlugin` flips it (§14). It is not a
  field of `Controls`: no simulation input reads the legend.
- **The cursor** is the last `CursorMoved` position (logical pixels) until a `CursorLeft` (G-04). The ray is the lent
  camera's `viewport_to_world` at that position, in the camera's world space, which is the simulation frame relative to
  the anchor here; the pixels the ABI's cursor latch counts are that position times the window's scale factor.
- **The cursor's projection** (task 57): `MOUSE_AIM_PROJECTION` is `MouseAimProjection::EveryLocalPlayer`, so every
  Live index's controls carry the one cursor's ray, as Unreal deprojects the shared cursor for every local player
  (`OgbControls-rationale.md` §6). `primary` is set for index 0 only, so only index 0 notes the cursor for the gamepad
  latch. Whether the projection becomes primary-only is the user's decision (queue item 18); `PrimaryOnly` is that
  change, in that one constant.
- **The local co-op keys** (task 57): `LOCAL_COOP_KEY_TABLE` maps the key names og-brawler may give (Unreal's `EKeys`
  names `Tab`, `End`, `Home`, `Insert`, `Delete`, `PageUp`, `PageDown` and `Enter`) to Bevy's `KeyCode`. At `build`,
  `LocalCoopKeys::of` looks up og-brawler's two names; a name with no entry, or names that cannot be read, logs
  `[OgBevy.LocalCoopKeys]` naming it and panics, so the app refuses to start rather than run without the keys.
  `LocalCoopKeys` (resource) holds the two keys.
- **Signs:** Bevy's sticks and D-pad are y up and its mouse motion y down, as the ABI takes them
  (`OgbControls-rationale.md` §2).

**Tests** (`tests/controls.rs`): `the_frame_sees_the_devices_of_its_own_update` (a W press written before an update is
seen by a system in `Frame` in that update; **seen failing** with `Controls` ordered after `Frame`);
`a_pressed_key_or_button_is_an_edge_and_a_held_one_a_level`; `a_local_player_that_is_not_live_gets_no_controls`;
`the_keyboard_and_mouse_drive_index_zero_and_gamepad_i_drives_index_i` (index 1 has the cursor's ray exactly when
`MOUSE_AIM_PROJECTION` reaches it); task 57's
`the_mouse_aims_projection_is_every_local_player_and_primary_only_reaches_index_zero_alone`,
`og_brawlers_local_coop_key_names_map_to_tab_and_end_and_a_name_with_no_entry_is_named`,
`the_add_key_sends_one_join_and_the_remove_key_one_leave_per_press` (a Tab press held over two updates and an End press:
one join, one leave) and
`gamepads_keep_their_connection_order_whatever_their_entity_ids_and_a_disconnect_moves_the_later_ones_up`. The unit tests
`a_player_that_leaves_live_has_its_scripted_input_cleared_and_the_others_keep_theirs` and
`a_notice_is_new_once_per_text_and_again_after_it_went_away` are in `lib.rs`. The unit test
`a_started_client_posts_every_local_controls_before_its_frame_and_an_opened_one_none` checks `drive`'s order. The
stand-in's `the_devices_install_gilrs_and_read_its_gamepad_entities` runs the plugin without `OgBrawlerPlugin`, so it
checks the plugin's own order: **seen failing** with that set ordered before `InputSystems` (the gamepad's RT not read).

## 13. The visualization (task 19)

<!-- lint-external-ref: bevy_gizmos -- a Cargo feature of Bevy 0.19.1 (gizmos), enabled in crates/bevy_og_brawler/Cargo.toml; the lint does not index Cargo.toml -->
<!-- lint-external-ref: bevy_gizmos_render -- a Cargo feature of Bevy 0.19.1 (gizmo rendering), enabled in apps/standin/Cargo.toml; the lint does not index Cargo.toml -->

`BrawlerVizPlugin` draws the peer's draw list (`OgbPresent-rationale.md`) in `Update`, after `OgBrawlerSystems::Present`.
It is a plugin of its own, beside `BrawlerRenderPlugin`, so the render plugin's one-mesh test still holds; an app adds
Bevy's `GizmoPlugin` (in `DefaultPlugins` with the `bevy_gizmos` feature this crate turns on) and, to see it, the
`bevy_gizmos_render` feature.

- **Triangles, meshes and boxes:** one dynamic mesh, made at startup with `RenderAssetUsages::MAIN_WORLD | RENDER_WORLD`
  (the main world keeps the attributes, so they can be rewritten), a `StandardMaterial` that is unlit, alpha-blended,
  two-sided and has no cull mode, and `NoFrustumCulling` (its bounds change every frame). Each frame rewrites its
  positions, linear vertex colours (from the sRGB8 bytes) and `u32` indices in command order, so the triangles keep
  og-brawler's submission order inside the mesh; a box is eight corners and twelve triangles. The three `Vec`s are taken
  out of the mesh, refilled and put back, and keep the capacity reserved at startup: `VIZ_VERTEX_CAPACITY` (1536 list
  vertices and eight per box, 1664) and `VIZ_INDEX_CAPACITY` (3392 and 36 per box, 3968). A frame without triangles hides
  the entity and leaves the mesh unwritten.
- **Lines and arcs:** immediate `Gizmos` lines in command order (the Backlog's Q-R2: lines as gizmos, version 0); an arc
  draws its segments. The line width is the gizmo group's default, not og-brawler's thickness.
- **Spheres and points:** pooled retained `Gizmo` entities (the Backlog's Q-R5: pooled, as wire), one per sphere drawn this frame: the spheres with a lifetime
  of zero or less in command order, then the points (Unreal's 50 cm red sphere), then the live timed spheres. Each uses
  a unit wire sphere of its colour (16 segments, Unreal's sphere segment count), made the first time the colour is seen,
  scaled by the radius; the pool grows on demand and a slot with nothing to draw takes an empty `GizmoAsset`, because the
  retained gizmos' extraction does not read `Visibility`.
- **`BrawlerVizStats`** keeps the frames drawn, the peaks, the overflow total, the mesh capacities and how often they
  changed; at `AppExit` the plugin logs `[OgBevy.Viz] frames= ... capacity_changes= overflow_total=`.
- **Tests:** `viz.rs`'s unit tests (one mesh in submission order with rebased indices and linear colours; an arc's
  segments in command order); `tests/viz.rs` runs a client app against an authority peer for 300 frames of device
  controls (back, back + right attack, left attack): the mesh equals the list's vertices in command order every frame,
  the entity is shown, the live pooled spheres equal the spheres listed, the capacities are `[1664, 1664, 3968]` and never
  change, no overflow, and one `[OgBevy.Viz]` line at exit. Seen failing: R4 indices not rebased, R5 arc segments
  skipped, R6 positions not reserved, R7 pool not hidden, R8 mesh never shown.

## 14. The HUD (task 37b)

<!-- lint-external-ref: bevy_egui -- the crate bevy_egui 0.42.0 from crates.io (Cargo.lock), not a crate of this tree -->
<!-- lint-external-ref: EguiPlugin -- bevy_egui 0.42.0's plugin, not a name of this tree -->
<!-- lint-external-ref: EguiPrimaryContextPass -- bevy_egui 0.42.0's schedule for the primary context's UI systems, not a name of this tree -->
<!-- lint-external-ref: default_fonts -- a Cargo feature of bevy_egui 0.42.0 (egui's bundled fonts), not a name of this tree -->
<!-- lint-external-ref: layout_no_wrap -- a method of egui 0.36's font view (epaint), not a name of this tree -->

`BrawlerHudPlugin` paints og-brawler's HUD draw list (`OgbHud-rationale.md`) over the primary egui context: the
scoreboard, the controls HUD, the local-player notice and the co-op hint. It is a plugin of its own; an app adds
`EguiPlugin` beside it, with the `render` feature of `bevy_egui` to see it.

- **The version.** `bevy_egui` `=0.42.0`, the release built against Bevy 0.19 (0.40 to 0.42 target Bevy 0.19, 0.43
  targets 0.20), with egui 0.36. This crate takes it with `default-features = false` and `default_fonts`, so it builds
  egui's fonts and context but no renderer, clipboard or picking; the stand-in adds `render`.
- **Each frame**, in `EguiPrimaryContextPass` (egui's pass has begun, so its fonts exist), the system sets the canvas to
  the context's content rect, builds the peer's list with `Peer::hud` and paints it on a foreground layer of its own,
  `HUD_LAYER`. With the window's scale factor at 1, as the stand-in sets it, egui's points are pixels.
- **The measure** is `EguiHudMeasure`: the size of egui's `layout_no_wrap` galley of the text, in the proportional font
  at `HUD_SMALL_FONT_POINTS` (12) times the scale. og-brawler lays every run out with that size, so the painted text and
  the layout agree.
- **The paint** is `paint_hud`: a rectangle filled with no rounding, a line as a stroke of the list's thickness, and a
  text run from its top-left corner in the font the measure used. Colours are og-brawler's linear floats, converted to
  egui's sRGB `Color32` (`hud_color`), as Unreal's canvas converts its linear colours.
- **`BrawlerHudSettings`** holds og-brawler's `HudSettings` and an on switch; **`BrawlerHudStats`** keeps the frames
  drawn, the last list's command count, hash, measure calls and texts, and the refusals, and the plugin logs
  `[OgBevy.Hud] frames= ... refused=` at `AppExit`.
- **The legend** opens and closes on `ToggleControlsLegend` (§12): in `PreUpdate`, after `OgBrawlerSystems::Controls`,
  the plugin flips `BrawlerHudSettings`' `settings.legend_open` once per message and logs
  `[OgBevy.Hud] legend_open= presses=`. The plugin registers the message too, so it runs without `DeviceControlsPlugin`.
- **The input history** is not drawn: og-brawler has no builder for it (`OgbHud-rationale.md` §3), and it stays off, its
  default.
- **Tests:** `tests/hud.rs`: the golden (`OgbHud-rationale.md` §4) and its +1 px case; the egui measure is finite, grows
  with the text and with the scale; every scripted state builds with the egui measure to the pinned command count; the
  painter emits one shape per command, in order, at the command's place and colour; the linear-to-sRGB colour; and
  `every_key_of_the_controls_panel_does_its_rows_action_in_bevy_and_h_or_view_opens_the_legend` (task 37b's rework):
  it builds og-brawler's collapsed Solo controls panel, maps each key text to a Bevy input by og-brawler's key names
  (`KeyGlyphs.h`), presses it in an app with `DeviceControlsPlugin` and `BrawlerHudPlugin`, and needs the rows in
  order to do block look, the four schemes in `MovementScheme` order and the legend, each key of a row the same; a
  scheme row's key must set the scheme that lights that row; H then opens the legend (the list grows to the open
  panel's) and the pad's View closes it. **Seen failing** with round 1's `Digit1` to `Digit4` scheme keys:
  `the panel shows "7" (row "7"); Bevy's Key(Digit7) did []`.

## 15. Gameplay events and match commands (task 29)

The C ABI's events and commands (`OgbEvents-rationale.md`, `OgbCapi-rationale.md` §16) reach Bevy as two messages.

- **`BrawlerEvent(Event)`.** `poll_events`, in `OgBrawlerSystems::Frame` after `drive_peer`, drains every record the
  peer's frame queued (`Peer::poll_events_into`), logs each as `[OgBevy.Event] tick= kind= id= other= state=
  was_predicted= observed= world=(...)` and writes it as a message. A system that plays a sound or keeps a score reads
  `BrawlerEvent` and acts on `Event::confirmed()`; a predicted record is for effects a host can take back. It runs only
  while the peer is started; `stop_on_exit` polls once more after `stop` (G-07).
- **`PeerCommand(Command)`.** `run_commands`, in the same set before `drive_peer`, sends each message to
  `Peer::command` and logs `[OgBevy.Command] <command> ok` or `refused: <error>`. A command is refused off the authority,
  before the session starts, and while the config's `seat_primary_on_connect` is on (`OgbCapi-guards.md` G-27); the
  stand-in turns it off with `--host-spawns` (`Standin-rationale.md` §15).
- **The order of the frame set** is `stream_terrain`, `run_commands`, `drive_peer`, `poll_events`,
  `read_local_player_notice`: a command written in `Update` is applied in the next frame's `PreUpdate` before the peer
  steps, and the events `drive_peer`'s peer frame queued are read in the same Bevy frame.
