<!-- SPDX-License-Identifier: BUSL-1.1 -->
# bevy_og_brawler — rationale

For `crates/bevy_og_brawler` (version 0, og-brawler-bevy task 6; the camera lend, task 24a; local co-op, task 55;
streamed terrain, task 11, §10): the
Bevy plugin that owns one og-brawler session peer and drives it from Bevy's schedule. It sits on the safe crate
`og-brawler` (`OgbCrates-rationale.md`) and adds no C++. One guard, `BevyOgBrawler-guards.md` G-01: an entity's tags are
its spawn's (§9). The frame-thread rule is the compiler's (§2), and the camera lend's rules are its tests' (§7, §8).

<!-- lint-external-ref: NonSend -- Bevy's non-Send resource parameter (bevy_ecs), not a file of this tree -->
<!-- lint-external-ref: NonSendMut -- Bevy's mutable non-Send resource parameter (bevy_ecs), not a file of this tree -->
<!-- lint-external-ref: App::insert_non_send -- a method of Bevy's App (bevy_app), not a file of this tree -->
<!-- lint-external-ref: App::run -- a method of Bevy's App (bevy_app), not a file of this tree -->
<!-- lint-external-ref: Plugin::build -- the method of Bevy's Plugin trait (bevy_app) that OgBrawlerPlugin implements -->
<!-- lint-external-ref: FixedUpdate -- Bevy's fixed-timestep schedule (bevy_app), not a file of this tree -->
<!-- lint-external-ref: DefaultPlugins -- Bevy's default plugin group (bevy_internal), not a file of this tree -->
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
| `OgBrawlerSystems::Frame` | `PreUpdate` | `drive_peer` | Sends this frame's `RequestLocalPlayerJoin` and `RequestLocalPlayerLeave` messages, joins first (§9). While the session runs on a client, posts each `Some` entry of `LocalScriptedInputs` with `set_scripted_input`. Then `frame(Time<Real>::delta())`. Then, until the session runs, `start_session` (a client's `NotReady` is retried next frame). Then reads `info()` and `counters()` into `PeerStatus`, and on a client `local_players()` into `LocalPlayers`. |
| `OgBrawlerSystems::Lend` | `PreUpdate`, after `Frame` | `lend_host_camera` | While the session runs and the host names a perspective camera: writes `LentCameraPose` into its transform and fov, and writes `SessionEntered` and `SessionLeft` (§8). |
| `OgBrawlerSystems::Present` | `Update` | `present_brawlers` | Once started: `brawlers_into`; despawns the entity of every sim id that left, spawns one entity per new brawler with `Brawler`, a default `BrawlerPose` and, for a local one, `LocalBrawler`; then `poses_into` and writes each pose into its entity's `BrawlerPose`. |
| `OgBrawlerSystems::Stop` | `Last` | `stop_on_exit` | On any `AppExit` message, if the peer is opened or started: reads the counters, `stop()`, logs the stop line. |

- **Order in one frame:** an app writes `LocalScriptedInputs` in `First` (or in `PreUpdate` before `Frame`), the peer
  frames in `PreUpdate`, the lent camera pose is written right after it (§8), the entities and poses are current in
  `Update` after `Present`, and a stop requested in any schedule of the frame happens in `Last`, before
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
| `[OgBevy.Peer] stopped role=<Role> result=<ok/error> frames=… registered=… refusals=… joined=… left=… stalls=… skips=… hard_resyncs=…` | `Last`, on `AppExit` |
| `[OgBevy.Error] <call> returned <error>` | §4 |
| `[OgBevy.CameraLend] entered camera=<entity>` | `Lend`, the lend began (§8) |
| `[OgBevy.CameraLend] left camera=<entity>` | `Lend`, the lend ended |
| `[OgBevy.CameraLend] refused camera=<entity> reason=…` | `Lend`, a named camera without a perspective projection; `Warn`, once per named entity |

## 6. What version 0 leaves for later tasks

- **Input:** only scripted input (`LocalScriptedInputs`, indexed by local player, `MAX_LOCAL_PLAYERS` = 4; since task 54
  the C ABI takes indices 0 to 3 and drops, and counts, an index whose local player is not live). Task 17 adds the controls path (`ogb_peer_set_controls`) beside it.
- **Presentation:** `BrawlerPose` holds the f32 local position, the rotation and the f64 world position. Task 16 maps it
  to a `Transform` and a model; the world position is local + the anchor (`Peer::anchor`), added in f64 by the C ABI
  (`OgbWorld-rationale.md` §12).
- **Co-op:** task 55 added the local-player set, the entity marks and the two request messages (§9). The keys that
  send the messages, the device rule, the camera's local set and the notice resource are task 57's.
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
  own default fov). It is a placeholder until task 48.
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

**A new local brawler's first poses are at the origin.** A client presents a brawler it has just registered at
(0, 0.06, 0) and rising, until the authority's first correction moves it, interpolated, to the authority's pose.
- For the joiner, with the primary already settled, the pose reached the seat (1.5 m beside the primary) after 5 to 10
  frames in 20 runs of the co-op test (the test prints each run's frame count).
- The primary does the same before its first correction, which is why the session tests wait for its spawn point.
- Task 57's director, which counts a local brawler from its first presented pose, would frame the origin for those
  frames.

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
