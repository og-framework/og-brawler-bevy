<!-- SPDX-License-Identifier: BUSL-1.1 -->
# The C ABI's guards

Prohibitions for `include/og_brawler.h`, `cpp/capi/OgbCapi.cpp`, `cpp/capi/OgbWorldStream.h` and
`cpp/capi/BrawlerBevyTraits.h`; the camera header, `cpp/capi/OgbCamera.h`, has its own (`OgbCamera-guards.md`), `cpp/capi/OgbControls.h` has its own (`OgbControls-guards.md`), and so have `cpp/capi/OgbPresent.h` (`OgbPresent-guards.md`), `cpp/capi/OgbHud.h` (`OgbHud-guards.md`) and `cpp/capi/OgbEvents.h` (`OgbEvents-guards.md`). Each has a tag at its site. Ids are never reused.

<!-- lint-external-ref: lc_coop_full_1 -- a run's tag: gate 58's kept run, in the initiative's gate folder outside this tree -->
<!-- lint-external-ref: host_match -- the scenario name run.py takes, and the module tools/scenario/host_match.py; the lint does not index .py files -->

## G-01 — one `SimulatableOwnerTraits<SimulatableBrawler>` per program

- **Site:** `cpp/capi/BrawlerBevyTraits.h`, the specialization.
- **Prohibition:** do not define another `SimulatableOwnerTraits<SimulatableBrawler>` in any translation unit that is linked
  with `og_brawler_capi` (a test, a Rust binary's C++), and do not change its two owners away from
  `ogsimhoststd::Channel<SimulatableBrawler>`.
- **Consequence:** two specializations break the one-definition rule without a diagnostic. The linker keeps one body of
  each inline function of `SimulationNetSync<SimulatableBrawler>` and `SimulationInputResolution<SimulatableBrawler>`, and
  one of the two programs' owners calls the other's code. og-brawler's task 4a measured 24 such shared functions between
  its Std case and the mock owners of og-brawler-tests' main test binary, and gave the Std case a binary of its own for
  that reason.
  og-sim-session's `SessionRuntime` asserts that both owners are its channel type, which is the Std link's `Channel`.
- **What breaks if it moves:** it must be seen before `OgbCapi.cpp` names `ogbCapi::Host`. It is in the traits header for
  that reason; a copy in a test file is the second definition this guard forbids.

## G-02 — the kill plane stays in the world identity

- **Site:** `cpp/capi/OgbCapi.cpp`, `worldIdentityOf`, the two kill-plane lines.
- **Prohibition:** do not drop the kill plane, the spawn points or any later static-data override of `ogb_peer_config` from
  the identity's bytes.
- **Consequence:** every peer seeds the ring-out spawn table and tests deaths with these values (`BrawlerStdGame`'s
  `beforeWorldBuild` writes them on every role). A client with a different kill plane or different spawn points is then
  admitted, and its brawlers die and respawn where the authority's do not. That is a standing divergence, corrected
  again and again, never refused.
- **Seen failing:** see `OgbCapi-rationale.md` §5.
- **What breaks if it moves:** the identity is computed once, in `ogb_peer_create`, from the config the game is built from.
  An override added after the identity, or read from somewhere else, is outside it.
  - og-net compares the identity only when no admit hook is set; with a hook, the hook alone decides (task 4's review note
    N1). Every Std server has one, og-sim-host's `StdAdmission`, which compares the identity before it refuses a full
    session (og-sim-host's `StdSessionHost-guards.md` G-01). An admit hook of this ABI's own, or a Std host whose hook
    checked only the free seats, would admit a client with another kill plane or other spawn points. Seen failing:
    `OgbCapi-rationale.md` §11.

## G-03 — the frame-thread check comes first

- **Site:** `cpp/capi/OgbCapi.cpp`, `enter`.
- **Prohibition:** do not remove the check, and do not let a peer function do any work before it.
- **Consequence:** the game instance has no lock. Its hooks, `placeAt` and its accessors run on the peer's frame thread
  (og-sim-host's `StdSessionHost-rationale.md` §12). Registration, unregistration, the present and the link's frame
  service are frame-thread operations in og-sim-session's `SessionThreads.h`. A call from another thread races them.
- **Seen failing:** with the check disabled in a scratch build, none of the wrong-thread case's 20 calls returned
  `OGB_WRONG_THREAD`: 10 did their work (`OGB_OK`; the other thread opened, stopped and destroyed the peer), 7 returned
  `OGB_WRONG_ROLE` and 3 `OGB_NOT_IMPLEMENTED`.
- **What breaks if it moves:** the frame thread is the thread that called `ogb_peer_create`. A check placed after the
  peer's state is read already raced.

## G-04 — a second start returns `OGB_ALREADY_STARTED`

- **Site:** `cpp/capi/OgbCapi.cpp`, `ogb_peer_start_session`, the phase test.
- **Prohibition:** do not let a peer reach `StdSessionHost::startSession` a second time, after a stop either.
- **Consequence:** the second start calls the game's `beforeWorldBuild` again, and `BrawlerRoster::seedSpawnPoints`'s
  `OG_CHECK` that the table is seeded once fails: the process prints the check and exits 3. One session per peer is the
  design (std-game design §6); a new session is a new peer.
- **Seen failing:** with the test removed in a scratch build, the second start printed `OG_CHECK failed:
  !m_spawnPointsSeeded (…BrawlerRoster.h:72)` and the test executable exited 3.
- **What breaks if it moves:** the test must come before anything `startSession` does, the client's readiness test
  included.

## G-05 — the authority refuses scripted input and controls

- **Site:** `cpp/capi/OgbCapi.cpp`, `checkInputRole`, which `ogb_peer_set_scripted_input` and `ogb_peer_set_controls` both
  call.
- **Prohibition:** do not post input on the authority.
- **Consequence:** the authority samples no input: `SessionThreads.h` gives it no `SampleInput` row, and the characters
  the seat desk registers (og-sim-host's `seatGranted`) carry no input provider. Their input arrives from the clients over the wire. A post would
  land in a mailbox that nothing reads, and the caller would believe it drove a brawler.
- **Seen failing:** with either call's role test removed in a scratch build, the validation case got `OGB_BAD_STATE` (scripted
  input) or, before task 17b implemented the controls, `OGB_NOT_IMPLEMENTED` (controls) on the authority instead of
  `OGB_WRONG_ROLE`. Since task 17b an unopened authority would get `OGB_BAD_STATE` for both.
- **What breaks if it moves:** the test sits after the argument checks, so a bad argument is reported as such on both
  roles.

## G-06 — the ABI never writes the session's static data

- **Site:** `cpp/capi/OgbCapi.cpp`, `ogb_peer_start_session`, the `startSession` call.
- **Prohibition:** do not call `runtime().editStaticData()` (or write the static data any other way) from `cpp/capi/`.
  An override goes into `BrawlerStdGameConfig`, through the game, and into the world identity (G-02).
- **Consequence:** the game's `beforeWorldBuild` seeds the spawn table and writes the kill plane after its own checks, in
  Unreal's order (the seed is once, and before the composition exists). A write from the ABI bypasses those checks and,
  unless it is also hashed, the handshake (std-game design R9).
- **What breaks if it moves:** nothing, as long as every static-data change goes through the game's config.

## G-07 — the own brawler is the roster's local entry of index 0

- **Site:** `cpp/capi/OgbCapi.cpp`, `ownSimIdOf`, the index test.
- **Prohibition:** do not take the client's own sim id from any local roster entry (`isLocal()`, the first or the last one).
- **Consequence:** since task 54 a client's roster can list several local entries, one per local player. A client that
  joins a local player before its own start (allowed once connected) can list the joiner too. Taken as the own brawler,
  the joiner would be registered at the start as the own brawler, `own_sim_id` would name it, and index 0's scripted
  input would drive it, while the real primary is adopted later as one more local brawler.
- **Seen failing:** with the test replaced by `entry.isLocal()` in a scratch build, the join-before-start case's own sim id
  was 2, the joiner's, against 1 (`OgbCapi-rationale.md` §11).
- **What breaks if it moves:** `ogb_peer_start_session` and the opened client's frame both read the own sim id through
  `ownSimIdOf`; a second reader must make the same test.

## G-08 — a client feeds the stream policy its simulated bodies, not its presented poses

- **Site:** `cpp/capi/OgbCapi.cpp`, `policyBodies`, the client branch that reads the display snapshot.
- **Prohibition:** do not feed a client's terrain policy (`ogbWorld::Streamer::frame`) from the presenter's poses
  (`renderSink().poses()`), as the authority's branch does; take each brawler's root position from the display snapshot's
  newest simulated state (counted at its start while G-23 holds it).
- **Consequence:** rule R is about the simulation's bodies. A client's presenter shows each brawler a frame or more behind
  its simulation, and before task 76d it showed a newly registered brawler's origin placeholder for one frame after the
  simulation had taken the authority's state. Fed with that pose, the policy marks the chunk at the origin late (`[Terrain.Late]`), and the
  scenario's late check fails. Measured: one late chunk at the origin per terrain_walk run, before this branch
  (`OgbWorld-rationale.md` §5).
- **What breaks if it moves:** an authority publishes no display snapshot, so its branch must keep the presenter's poses;
  the two branches are not interchangeable.

## G-12 — a world coordinate enters the sim frame only through `WorldAnchor::toSim`, in double

- **Site:** `cpp/capi/OgbWorldStream.h`, `Lattice::chunkCorner`, the conversion every chunk translation and the policy
  grid's origin take; `simHeight`, `simSpawnPoint` and `simKillPlaneOf` follow the same rule (`OgbWorld-rationale.md` §12,
  the table).
- **Prohibition:** do not narrow a world coordinate (a chunk corner, a height, a spawn point, the kill plane) to f32 before
  the anchor is subtracted, and do not skip the subtraction. Every one goes through og-sim's `WorldAnchor::toSim`.
- **Consequence:** far from the origin, a world f32 has a coarse step (2 mm at 30 km, 7.8 mm at 100 km). Wherever a world
  value is not f32-exact (a spacing that is not a short binary fraction, a fractional height), a value narrowed first is
  off by up to half that step, each chunk corner on its own, so the seam between two chunks opens or overlaps. Without the
  subtraction, the chunks sit A metres from the bodies, and the policy's grid measures the wrong distances.
- **What catches it:** `OgbWorld.ChunkOffsetsAreExactInFloatWithin64ChunksOfAnAnchorUpTo100Km`.

## G-13 — a pose's `world` is its `local` plus the anchor, added in double

- **Site:** `cpp/capi/OgbCapi.cpp`, `ogb_peer_poses`, the pose's `world`.
- **Prohibition:** do not build `ogb_pose::world` from the f32 `local` alone, nor add the anchor in f32. It is og-sim's
  `WorldAnchor::toWorld(local)`.
- **Consequence:** without the anchor, a host draws every brawler A metres from its terrain; added in f32, the sum loses
  the sim value's low bits (one f32 step at 30 km is 2 mm), so `world − A` is no longer `local` and a host that converts
  back gets another position.
- **What catches it:** `OgbWorld.Session.AtAnAnchorAClientDropsOntoTheTerrainAndPosesComeOutInWorldMetres`.

## G-14 — `ogb_peer_camera` steps the client's camera once per peer frame

- **Site:** `cpp/capi/OgbCapi.cpp`, `ogb_peer_camera`, the test of `cameraFrame` against the peer's frame count.
- **Prohibition:** do not remove the per-frame cache, and do not step the director from anywhere but this one call. A
  second call in the same peer frame, for any local index, returns the first call's view, at the first call's aspect.
- **Consequence:** the director integrates every rig and moves the shared camera and the blend by the delta it is given
  (the peer's last frame period, `OgbCamera-rationale.md` §1). Without the cache, a host that asks twice in one frame
  (two systems, or one call per local index) steps them twice by one frame's delta: the return to the target pitch, the
  frame-up return, the slope-yaw ease, the group follow and the 0.25 s blend run at twice their rates, and the sweep
  runs twice. Each call also takes the players' look input (`takeSoloLookControls`), so a second step would see none.
- **Not seen failing:** with no look input, the rig sits at its seeded rotation in the tests' walks, so a second step
  changes nothing a test can see.
- **What breaks if it moves:** `ogb_peer_set_camera_settings` clears the cache (`cameraFrame`) and makes a new director,
  so new settings take effect at the next call, in the same frame too. The cache is one view for the whole peer: one
  viewport. A host with two viewports of different aspects would need the cache keyed by aspect too.

## G-15 — the brawler model is built once and lives until the process ends

- **Site:** `cpp/capi/OgbCapi.cpp`, `sharedBrawlerModel`, the function-local `static`.
- **Prohibition:** do not build the model per call, per peer, or in anything that can be freed or rebuilt (a peer
  member, a cache that is cleared). `ogb_humanoid_model` hands out pointers into it.
- **Consequence:** og-brawler's `humanoid_model` gives those pointers to Rust as `&'static` slices
  (`OgbCrates-guards.md` G-02), and bevy_og_brawler copies them into its body mesh once. A model rebuilt per call
  leaves every earlier slice dangling; one owned by a peer dangles when the peer is destroyed, while the mesh data a
  host still holds was read from it.
- **What catches it:** a per-call rebuild: two calls must return the same pointers, in
  `the_humanoid_model_is_one_static_triangle_mesh` (`crates/og-brawler/tests/api.rs`) and in the reserved-name case of
  `OgbCapiValidationTest.cpp`.
- **What breaks if it moves:** the model takes no peer: it is og-brawler's `buildBrawlerModel` of the default
  visualization data and the static movement data's capsule half height and ride height, the same for every peer.

## G-16 — a client adopts a brawler only on applied ground; no timeout

- **Site:** `cpp/capi/OgbCapi.cpp`, `gateClientStart`, the test that returns false while `ground.applied` is false.
- **Prohibition:** do not let the start gate return true before `Streamer::groundApplied` says every batch of the start's
  target disc, other than a batch refused for a slot collision, is added and applied (its add index at or below
  `StreamedChanges::appliedPosts()`), and do not add a timeout, a frame count or a fallback that adopts anyway. Applied
  means processed by the step; a refused add counts too, so this assumes the step refuses none, rule R's invariant
  (`OgbWorld-rationale.md` §13).
- **Consequence:** the start is unsound without its ground (`OgbWorld-rationale.md` §13). A brawler started where its
  client's world has no terrain falls through it from its first step. A client counts every brawler from its
  registration (`OgbWorld-rationale.md` §5), so the batches still missing under it are first wanted within G of a
  counted body: the policy plans them late (`[Terrain.Late]`) and holds them out while the body stays within G, as rule
  R requires, so the ground never arrives under a brawler that is already falling. Under the
  admission rule before task 11b, such a brawler was never counted and its ground never wanted: the liveness gap of
  `OgbWorld-rationale.md` §11. A batch that is posted but not yet applied is no ground either: a post can wait in `StreamedChanges` while 48 changes are outstanding
  (`OgbWorld-rationale.md` §7), and the step thread applies it only at a later step.
- **Seen failing:** the unit case `OgbWorld.TheStartGroundIsTheTargetDiscAndCountsOnlyAppliedAdds`, with the applied index
  ignored (true while the index is above the applied count) and with a centre-distance set (true with a corner batch
  missing); `OgbWorld.AStartDiscBatchRefusedForASlotCollisionIsListedAndSkipped` with the collided batch not skipped
  (false once every other batch is applied). End to end, `OgbWorld.Session.AClientsGateWaitsForTheGroundOfABrawlerThatWalkedOffItsSpawn`
  with the gate's applied count taken as all (`[Terrain.Start]`'s `applied` above its `posted`) and with the start not
  made a stream target (no `[Terrain.Start]` for the walked brawler in 20 s). og-sim-host logs `[Warning][SimHost.ClientStart] … waits to start` every 2 s while a gate keeps refusing; that
  line, not a timeout, is how a broken provider shows.
- **What breaks if it moves:** the gate runs inside og-sim-host's `adoptRoster`, before the entity is added. Moved after
  the add, the entity's bodies are created and the start approved without the check.

## G-17 — a start target is erased only after a plan has seen its counted body

- **Site:** `cpp/capi/OgbCapi.cpp`, `countBody`, the call of `StartTargets::counted` on a client.
- **Prohibition:** do not erase a brawler's start target before the brawler is counted: not at the gate's approval, not at
  registration, and not before `countBody` has pushed the body into this frame's bodies.
- **Consequence:** between the approval and the first count, the target is the only thing that holds the start's disc:
  no counted body is near it. Erased early, every batch of the disc that no body has come within G of for the evict
  delay (22 ticks) is removed, and the first counted frame finds the ground under the brawler late.
- **Seen failing:** `OgbWorld.AStartTargetHoldsItsDiscUntilTheBrawlerIsCounted` with `StartTargets::approve` erasing the
  target: 8 of the disc's batches removed and one late onset under the start; the same case with `counted` reporting a
  release but keeping the target. With the call deleted from `countBody`, both client session cases fail: no
  `[Terrain.StartReleased]` for a started, counted brawler (each must have exactly one, after its first counted
  `[Terrain.Body]`).
- **What breaks if it moves:** the erase takes effect at the next `setStartTargets`, in the next frame's
  `serviceClientFrame`. This frame's plan already holds the target, so one plan sees both the body and the target. An
  erase moved into `serviceClientFrame` (before `serviceWorld`) would drop the target from the plan that first counts the
  body.

## G-18 — a client adds no entity outside `adoptRoster`

- **Site:** `cpp/capi/OgbCapi.cpp`, `ogb_peer_start_session`, where a client's direct add of its own brawler was, after the
  first drain of the streamed changes.
- **Prohibition:** do not add the client's own brawler (or any client entity) with `addEntity` at the start or anywhere
  else outside og-sim-host's gated `adoptRoster`.
- **Consequence:** with the client start on (every client peer calls `startClientsAtAuthority()` at creation), og-sim-host's
  `StdPort::bodiesCreated` `OG_CHECK`s that each client entity's start was approved, and aborts the client (exit 3). The
  own brawler is a listed roster entry before the start (`ownSimIdOf` reads it there, G-07), so `adoptRoster` adopts it
  as a local entity with its mailbox, like any local entry.
- **Seen failing:** the direct add restored in a scratch build: the session case aborts at that `OG_CHECK`
  (`OgbCapi-rationale.md` §6).
- **What breaks if it moves:** nothing reads the own entity between the start and its first adoption.
  `ogb_peer_set_scripted_input` posts to the mailbox by sim id, so an input posted before the adoption is kept;
  `ogb_peer_brawlers` lists registered ids only; the camera finds no applied pose and resets.

## G-19 — a local brawler's provider reads its controls once they drive it, else its mailbox

- **Site:** `cpp/capi/OgbCapi.cpp`, `localProviderOf`, the provider `adoptRoster` registers for each local brawler.
- **Prohibition:** do not capture the peer, the controls map or a raw `LocalControls*` in the provider; it holds a
  `shared_ptr` and the mailbox provider by value. Do not read the mailbox for a brawler its controls drive, or the
  controls for one they do not.
- **Consequence:** the provider runs on the step thread, and the frame thread erases a brawler's controls when the roster
  drops it (`sweepControls`). A raw pointer would dangle for the steps already queued. Reading the mailbox for a driven
  brawler would step it on stale scripted input, and reading the controls of an undriven one would step zero input,
  since `buildPlayerInput` returns zero before any publish.
- **Seen failing:** with the provider returning the mailbox always, `OgbControls.HeldMoveKeysWalkTheOwnBrawlerThroughTheStep`
  fails: the brawler moves (0, 0) m.
- **What breaks if it moves:** `adoptRoster` asks for the provider once, at the adoption. A brawler driven later still
  reads its controls, because the provider tests `driven()` at each step.

## G-20 — a client stages and publishes its controls before its steps, on the frame thread

- **Site:** `cpp/capi/OgbCapi.cpp`, `ogb_peer_frame`, the `stageControls` call before `host->frame`.
- **Prohibition:** do not move the stage and publish after `host->frame`, onto another thread, or into a call the host
  may skip.
- **Consequence:** `host->frame` runs this frame's steps: a client's tick driver steps `Inline` or `FrameBounded`,
  inside `startFrame` and `endFrame` (`FreeRunning` is the authority's). A sample published after it reaches the next
  frame's steps, one frame later than Unreal, which publishes at its session's `sampleInput` before the steps. `publishSample`
  `OG_CHECK`s one producer thread, so a publish from a second thread aborts the client.
- **Seen failing:** with the stage moved after `host->frame`, `OgbControls.ThisFramesControlsReachThisFramesSteps`
  fails: the forward frame's step stepped `moveDirectionWorld` (0, 0, 0). The golden and the walk case pass that mutant
  (the golden stages through the seam; the walk only starts a frame later).
- **What breaks if it moves:** og-sim-host's `StdPort::sampleInput` is empty and lives in `extern/`. If it ever calls a
  host hook, the publish belongs there.

## G-21 — a brawler's visualization states are made once, while it is listed

<!-- lint-external-ref: initializeWithManager -- a member of og-brawler-unreal's UOGBrawlerSimulatableComponent, outside this tree -->

- **Site:** `cpp/capi/OgbCapi.cpp`, `vizStatesFor`, before the call of og-brawler's `registerVizVolumes`.
- **Prohibition:** do not register a brawler's target-visualization volume again while its states exist: no rebuild of
  the states each frame, no clear of `vizStates` outside the roster sweep in `visualizeBrawlers`.
- **Consequence:** `SessionRuntime::registerVizVolume` has no unregister, so each registration is a query volume the
  viz world keeps for the session; rebuilt states also lose what the target, aim and block-prediction visualizations
  carry from frame to frame. Unreal registers the volume once, in `initializeWithManager`.
- **Seen failing:** with `vizStates` cleared each frame,
  `OgbPresent.AStartedClientDrawsItsBrawlersAttackGuardAndProjectileIntoStableBuffers` counts a volume per frame.

## G-22 — the camera lists a local player only once it is Live and presented

- **Site:** `cpp/capi/OgbCapi.cpp`, `ogb_peer_camera`, the `else if` that takes a non-primary index's sim id only when its
  state is `Live`.
- **Prohibition:** do not list a `Requested` or `Leaving` local player, and do not list any player before its applied
  pose and pose frame exist (the `continue`s below the tag).
- **Consequence:** the director's mode is the count of listed brawlers (`viewFor`), so listing a player the server has
  not yet seated, or one with no pose, turns the camera Shared before the second brawler is drawn, framing a brawler
  that is not there. Unreal's camera controller lists only the brawlers it presents.
- **Seen failing:** a mutant that lists a `Requested` player at the primary's root turns the windowed session's camera
  Shared before the joiner's first pose, and its frame check fails (task 57's seen-failing case (c)).
- **What breaks if it moves:** `cameraForward` is written for the listed indices only, so the forward a Live player's
  controls stage is the view's exactly while it is listed.

## G-23 — a client counts a started brawler at its start until its displayed state is within the start's reach

- **Site:** `cpp/capi/OgbCapi.cpp`, `policyBodies`' client branch, the call of `ClientStarts::place` whose position
  `countBody` counts.
- **Prohibition:** do not count a client brawler at the display snapshot's root position in place of `place`'s position,
  and do not latch a started brawler as its own before `place` finds its displayed state within v_max · Δt · (age + 1) of
  its start, or its age past the start budget.
- **Consequence:** the first state a client's display snapshot lists for a newly started brawler can be the sim origin:
  og-simulation's `applyResimAll` restores the brawler's empty correction-cache slot when a resimulation runs in the step
  its start is applied in (`OgbWorld-rationale.md` §13, "The first displayed state"). Counted there, the policy wants
  the origin's chunk within G of a body, and when no player is near the origin the chunk is planned late. Measured
  before this rule: gate 58's F1, one `[Terrain.Late] coord=467,467` on both clients of `lc_coop_duel_2` (task 11's
  `late` check failed), and 15 first counts at the origin across gate 58's client logs.
- **Seen failing:** `OgbWorld.AStartedBrawlerWhoseFirstDisplayedStateIsTheEmptySlotIsCountedAtItsStart` with `place`'s
  ownership test forced true (the count before this rule): 13 of its 40 assertions fail, the first being that `lc_coop_duel_2`'s
  empty-slot state (0, −0.003, 0), 189.600 m from the start, is counted where it is displayed. End to end, gate 58's
  `origin-counts` check, gated since task 83, fails on both clients of `lc_coop_duel_2` and on `lc_coop_full_1`'s client4.
- **What breaks if it moves:** `place` must run before `countBody` in the same frame, with the display snapshot's
  prediction tick (the tick `[Terrain.Registered]` ages against). Called after it, the frame counts the displayed state;
  called with the peer's policy tick on an authority's clock it would age the start wrongly. The hold's lines
  (`notePlacement`) are logged after the count, so `[Terrain.Body]` still follows `[Terrain.Registered]` directly.

## G-24 — a client's scoreboard score stays 0 until a score path exists

- **Site:** `cpp/capi/OgbCapi.cpp`, `scoreboardRowsOf`, the score line.
- **Prohibition:** do not fill a scoreboard row's score from a client's own runtime, its simulation state or any count
  it makes itself.
- **Consequence:** the ring-out score is `brawlerRingout::ScoreSystem`'s, which is `AuthorityOnly`; Unreal's scoreboard
  reads it from the character's replicated score. A client of this library has no such channel, so any number it made
  itself would be a second score that the authority's can disagree with, drawn as if it were the match's.
- **What breaks if it moves:** a score path from the authority (a session message or a presentation slice) is the
  change that replaces this line; the row's other fields stay the display state's.

## G-25 — the controls HUD draws only for a client's own presented brawler

- **Site:** `cpp/capi/OgbCapi.cpp`, `matchHudOfPeer`, the controls branch.
- **Prohibition:** do not draw the controls HUD on the authority, before the peer starts, or before the client's own
  brawler has an applied pose.
- **Consequence:** the controls HUD reads the primary player's live controls and the client's camera. Unreal's draws
  nothing while its player has no brawler (spawning, spectating). Drawn earlier, it shows a scheme and a camera for a
  player that has none, and the authority, which has no local player, would show one.
- **What breaks if it moves:** `presentsOwnBrawler` reads the render sink's poses, which `ogb_peer_frame` writes; the
  HUD must be built after the frame, as `ogb_peer_present` is.

## G-26 — a commanded brawler's removal returns its seat to the desk

- **Site:** `cpp/capi/OgbCapi.cpp`, `despawnCommanded`, the `removeEntity` call.
- **Prohibition:** do not remove a commanded brawler without the desk's `hostCharacterRemoved`, and do not call it for a
  brawler the command did not count with `hostCharacterAdded`.
- **Consequence:** `spawnCommanded` counts each brawler it seats with `hostCharacterAdded`, which refuses once the desk's
  seats are full. Removed without the matching call, every stop leaks the stopped match's seats, and after enough
  rounds `OGB_COMMAND_START_MATCH` seats nobody (`[Warning][OgbCapi.Command] ... refused: no seat is free`). Called for
  a brawler the desk seated itself, the count drops below the brawlers that exist and a later join is seated past the
  cap.
- **Seen failing:** poison G26 (task 29 rework 1): no `hostCharacterRemoved` in `despawnCommanded`.
  `OgbEvents.AStalledClientsPredictionTheServerNeverHadIsFlaggedByTheStreamAndADespawnFreesTheSeat` fails: on its
  one-seat server the spawn after a successful despawn is refused (`OGB_LOCAL_PLAYER_LIMIT`, `refused: no seat is
  free`). `OgbCapi.AHostStartsStopsAndRestartsAMatchAndAClientConfirmsItsPredictedDeaths` and the `host_match` run seat
  the same connections again after a stop, under the default cap.
- **What breaks if it moves:** the commanded seats are not in the host's own seat list, so the host's disconnect path
  does not remove them; `serviceCommands` does, with this function (`why=disconnected`).

## G-27 — a command needs a started authority whose desk does not seat primaries

- **Site:** `cpp/capi/OgbCapi.cpp`, `ogb_peer_command`, the phase and `seat_primary_on_connect` test.
- **Prohibition:** do not accept a command before `OGB_PHASE_STARTED`, or while `seat_primary_on_connect` is non-zero.
- **Consequence:** with the desk seating each connection's primary as it connects, that primary is the desk's: a stop
  leaves it, and a spawn for it returns `OGB_BAD_STATE`, so the match a host commands is not the match it sees. Before
  the session starts there is no runtime to seat into.
- **Seen failing:** `OgbCapi.ACommandIsRefusedOffTheAuthorityBeforeItsStartAndWhileTheDeskSeatsPrimaries`.
- **What breaks if it moves:** `ogb_peer_frame` runs `serviceCommands` only on a started authority; a command accepted
  earlier would set `matchRunning` for a session that may never start.

## G-28 — a command seats a connection's primary only

- **Site:** `cpp/capi/OgbCapi.cpp`, `ogb_peer_command`, the `local_index` test.
- **Prohibition:** do not accept a `SPAWN` or `DESPAWN` for a `local_index` other than 0.
- **Consequence:** a client's other local players join by their own request (`ogb_peer_local_player_request`), which the
  desk seats and the client tracks in its local-player set. A secondary seated by command is one the client never asked
  for: it has no local player at that index to drive it, and the desk's count of the client's players no longer matches
  the client's.
- **Seen failing:** the same test as G-27 returns `OGB_INVALID_ARGUMENT` for index 1.
- **What breaks if it moves:** `ogb_command::local_index` is in the ABI for a later version; a version that lifts this
  rule needs the client to adopt a commanded secondary.

## G-29 — a client's own id follows the authority's re-seat of its primary

- **Site:** `cpp/capi/OgbCapi.cpp`, `serviceClientFrame`, the `ownSimIdOf` test after the opened branch.
- **Prohibition:** do not keep the id `ogb_peer_start_session` read once the roster lists another id at the primary index.
- **Consequence:** `ogb_peer_info`'s `own_sim_id`, the primary's input routing, the presented own brawler and the
  controls HUD read `ownSimId`. When a host stops a match and starts another, its brawlers are seated under new ids;
  kept at the first id, a client follows and drives a brawler the authority removed.
- **Seen failing:** poison P8 (task 29): the test made false.
  `OgbCapi.AHostStartsStopsAndRestartsAMatchAndAClientConfirmsItsPredictedDeaths` fails on the move and its
  `[OgbCapi.Own]` line. Before this line existed, a `host_match` run's client kept `own_sim_id=1` while its index 0
  went Live as id 3.
- **What breaks if it moves:** the roster is read by `forEachListedEntry`; a frame where the roster lists no primary
  keeps the last id, as before.

## G-30 — an event's `world` is its `local` plus the anchor, added in double

- **Site:** `cpp/capi/OgbCapi.cpp`, `ogb_peer_poll_events`, the event's `world`.
- **Prohibition:** do not build `ogb_event::world` from the f32 `local` alone, nor add the anchor in f32. It is og-sim's
  `WorldAnchor::toWorld(local)`, as for a pose (G-13).
- **Consequence:** without the anchor, a host places a death marker A metres from where its brawler fell; added in f32,
  the sum loses the sim value's low bits, and `world − A` is no longer `local`.
- **Seen failing:** `OgbEvents.EveryAuthorityRingoutDeathIsOneConfirmedEventWithItsTickAndId` checks `world == local` at
  anchor 0; no anchored event test.
- **What breaks if it moves:** `local` is the position at the observed tick, read on the step thread; the anchor is the
  peer's, constant for its life.

## G-31 — a client's own storage is its prediction, never the authority's word

- **Site:** `cpp/capi/OgbCapi.cpp`, `observeStep_Step`, the choice of the list the peer's storage is derived into.
- **Prohibition:** do not derive a client's storage into the authority list. On a client, only the synced correction
  states (`readAuthorityStream_Step`) are the authority's.
- **Consequence:** a client's storage holds its prediction, resimulated as corrections land. Read as the authority, a
  client reports every event it predicts `CONFIRMED`, including those the server never logs, and never sets
  `OGB_EVENT_WAS_PREDICTED`.
- **Seen failing:** poison P2 (task 29): the client's storage into the authority list.
  `OgbCapi.AHostStartsStopsAndRestartsAMatchAndAClientConfirmsItsPredictedDeaths` fails: the client confirms a death the
  server never had, and none of its confirmed deaths was predicted first.
- **What breaks if it moves:** on the authority the storage is the authority's state after each tick, and it is the only
  source; the correction channels exist only on a client.

## §R — Retired ids

⛔ **An id is never reused.** A retired id may be named in prose; it may never again appear as a `⛔G-nn` tag.

### G-10 — RETIRED (task 11, rework 2): an adopted authority state counted once the tick after it was replayed

Rework 1's lineage rule, at the site of the agreement search G-11 guarded until task 11b: admit on `AuthorityAgreedKeptPrediction`, or on `AuthorityAdopted` that is
the newest tick or is followed by `Replayed`. It infers the live state's lineage from slot provenance, which H1 and H2
break (`OgbWorld-rationale.md` §5), and it read two values of a fenced column. Replaced by agreement (G-09, G-11, both
retired below). Run as a mutant in rework 2, it passes both far-spawn cases, as expected: H2 needs two landings in one receive.

### G-09 — RETIRED (task 11b): a client counts a brawler only once the authority has agreed with its state; keep the latch

The skip in `policyBodies`' client branch: a brawler not yet counted, with no agreeing slot in its applied window
(the agreement search, G-11), was left out of the terrain policy, and `backedSince` kept it counted once seen agreed. It kept a
client's origin placeholder (task 55's finding) out of the policy. Measured without it, before task 76d: one
`[Terrain.Late]` at the origin per terrain_walk run, and four per join at 100 and 144 Hz frames with a spawn at (400, 400)
when an adopted or landed slot admitted (F2). Task 76d removed the placeholder at its source: a client starts every
brawler at the authority's position, on applied ground (G-16). Task 11b removed the rule, so a client counts every
registered brawler from its registration (`OgbWorld-rationale.md` §5, the soundness argument in §13). `backedSince`
stays as the set of bodies counted in the previous frame, so `[Terrain.Body]` logs a body when it enters the policy,
not every frame.

### G-11 — RETIRED (task 11b): admit on the authority's agreement only: not on an adoption, a landing or a lineage pattern

The `AuthorityAgreedKeptPrediction` test in the agreement search, a function of `OgbCapi.cpp` that task 11b removed. It forbade admitting on an `AuthorityAdopted` slot, on a
landed correction (`appliedCaptureRef` `Ref` or `Sentinel`) or on a lineage pattern, and reading any other provenance
value. Measured (F2): with a landed-slot test (M-landed) or an any-authority-slot test (M-anyslot), the far-spawn case
counted the brawler at the origin, 7.4 to 8.6 m below it, with four late chunks, in four of four runs at 100 and 144 Hz.
It was the one reader of og-simulation's fenced slot-provenance column (`SlotStateProvenance.h` FENCE 2) outside
og-simulation, allowed by the lead's ruling of 2026-12-01 23:37 (Plan A) until task 11b. Task 11b removed it with the
admission rule, and with it every provenance name in this repository; task 75's query, planned to replace the read,
was superseded.
