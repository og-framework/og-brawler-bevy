<!-- SPDX-License-Identifier: BUSL-1.1 -->
# bevy_og_brawler — rationale

For `crates/bevy_og_brawler` (version 0, og-brawler-bevy task 6): the Bevy plugin that owns one og-brawler session peer
and drives it from Bevy's schedule. It sits on the safe crate `og-brawler` (`OgbCrates-rationale.md`) and adds no C++.
There are no guards: the one rule that matters, the frame-thread rule, is the compiler's (§2).

<!-- lint-external-ref: NonSend -- Bevy's non-Send resource parameter (bevy_ecs), not a file of this tree -->
<!-- lint-external-ref: NonSendMut -- Bevy's mutable non-Send resource parameter (bevy_ecs), not a file of this tree -->
<!-- lint-external-ref: App::insert_non_send -- a method of Bevy's App (bevy_app), not a file of this tree -->
<!-- lint-external-ref: App::run -- a method of Bevy's App (bevy_app), not a file of this tree -->
<!-- lint-external-ref: Plugin::build -- the method of Bevy's Plugin trait (bevy_app) that OgBrawlerPlugin implements -->
<!-- lint-external-ref: FixedUpdate -- Bevy's fixed-timestep schedule (bevy_app), not a file of this tree -->

## 1. Bevy and its features

- **Version:** `bevy = "=0.19.1"`, the latest 0.19 patch release on crates.io on 2026-11-30 (0.19.0 was 2026-06-19,
  0.19.1 2026-08-13). D9 (amended 2026-11-30) pins the host game's minor version, 0.19. Licence: MIT OR Apache-2.0.
- **Features:** `default-features = false` and `std`. The plugin needs only `bevy_app`, `bevy_ecs`, `bevy_time` and
  `bevy_math`, which `bevy` always builds. A host adds its own features (rendering, windows); Cargo unifies them.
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
| `OgBrawlerSystems::Frame` | `PreUpdate` | `drive_peer` | While the session runs on a client, posts each `Some` entry of `LocalScriptedInputs` with `set_scripted_input`. Then `frame(Time<Real>::delta())`. Then, until the session runs, `start_session` (a client's `NotReady` is retried next frame). Then reads `info()` and `counters()` into `PeerStatus`. |
| `OgBrawlerSystems::Present` | `Update` | `present_brawlers` | Once started: `brawlers_into`; despawns the entity of every sim id that left, spawns one entity per new brawler with `Brawler` and a default `BrawlerPose`; then `poses_into` and writes each pose into its entity's `BrawlerPose`. |
| `OgBrawlerSystems::Stop` | `Last` | `stop_on_exit` | On any `AppExit` message, if the peer is opened or started: reads the counters, `stop()`, logs the stop line. |

- **Order in one frame:** an app writes `LocalScriptedInputs` in `First` (or in `PreUpdate` before `Frame`), the peer
  frames in `PreUpdate`, the entities and poses are current in `Update` after `Present`, and a stop requested in any
  schedule of the frame happens in `Last`, before `ScheduleRunnerPlugin` checks `should_exit`. This is design D3's
  schedule; Bevy's `FixedUpdate` is not used, because the tick driver owns the 60 Hz step.
- **New sim ids** are spawned in the order `ogb_peer_brawlers` lists them; an id is never reused by the authority
  (og-brawler's roster), so a despawn followed by a spawn is always a new brawler.
- **The entities are the plugin's:** `BrawlerEntities` maps sim id to entity. A host adds its own components to them
  (task 16's transform and model, task 55's local-player marks); it must not despawn them, or the next `Present` pass
  despawns nothing and the id keeps a dead entity.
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

The plugin logs at `Info` on target `bevy_og_brawler` (`LOG_TARGET`). The C++ side's lines arrive on `og_brawler::cpp`
through og-brawler's sink, drained by each peer call (`OgbCrates-rationale.md` §5). The scenario's checks key on these:

| Line | When |
|---|---|
| `[OgBevy.Peer] opened role=<Role> port=<P>` | `Plugin::build`, after `open` |
| `[OgBevy.Peer] session started role=<Role> port=<P> own_sim_id=<N>` | the frame whose `start_session` succeeded; the start-up tags come between `opened` and this line |
| `[OgBevy.Brawler] spawned sim_id=<N> local=<0/1> local_index=<i/none>` | `Present`, a new brawler |
| `[OgBevy.Brawler] despawned sim_id=<N>` | `Present`, a brawler left |
| `[OgBevy.Peer] stopped role=<Role> result=<ok/error> frames=… registered=… refusals=… joined=… left=… stalls=… skips=… hard_resyncs=…` | `Last`, on `AppExit` |
| `[OgBevy.Error] <call> returned <error>` | §4 |

## 6. What version 0 leaves for later tasks

- **Input:** only scripted input (`LocalScriptedInputs`, indexed by local player, `MAX_LOCAL_PLAYERS` = 4; the C ABI v0
  accepts index 0 only). Task 17 adds the controls path (`ogb_peer_set_controls`) beside it.
- **Presentation:** `BrawlerPose` holds the f32 local position, the rotation and the f64 world position. Task 16 maps it
  to a `Transform` and a model; the anchor (`Peer::anchor`) is 0 in v0.
- **Co-op (task 55):** the local-player set and its entity marks.
- **Resim and correction counters:** the C ABI v0 has none (task 4's A5); the scenario reads them from the logs.

## 7. Tests

**The call order inside `Frame`** (`src/lib.rs`, unit tests). `drive_peer` hands the peer to `drive`, which is generic
over the private trait `FrameDoor` (`set_scripted_input`, `frame`, `start_session`, `info`, `counters`; `Peer` implements
it by forwarding). The order is one system's code, invisible to any probe system, so three unit tests drive a recording
fake and pin the call sequence:
- `a_started_client_posts_every_local_input_before_its_frame_and_starts_nothing`: inputs at indices 0 and 2 →
  `input 0`, `input 2`, `frame`.
- `an_opened_client_frames_then_starts_and_posts_no_input_until_started`: not ready → `frame`, `start`; ready →
  `frame`, `start`, and the status is `Started`; the next call → `input 0`, `frame`.
- `an_authority_posts_no_input_and_a_stopped_peer_is_not_driven`: an authority → `frame` only; a stopped peer → no call.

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
