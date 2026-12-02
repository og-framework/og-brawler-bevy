<!-- SPDX-License-Identifier: BUSL-1.1 -->
# The C ABI's guards

Prohibitions for `include/og_brawler.h`, `cpp/capi/OgbCapi.cpp`, `cpp/capi/OgbWorldStream.h` and
`cpp/capi/BrawlerBevyTraits.h`. Each has a tag at its site. Ids are never reused.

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
  input) or `OGB_NOT_IMPLEMENTED` (controls) on the authority instead of `OGB_WRONG_ROLE`.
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
  newest simulated state.
- **Consequence:** rule R is about the simulation's bodies. A client's presenter shows each brawler a frame or more behind
  its simulation, and shows a newly registered brawler's origin placeholder for one frame after the simulation has taken
  the authority's state. Fed with that pose, the policy marks the chunk at the origin late (`[Terrain.Late]`), and the
  scenario's late check fails. Measured: one late chunk at the origin per terrain_walk run, before this branch
  (`OgbWorld-rationale.md` §5).
- **What breaks if it moves:** an authority publishes no display snapshot, so its branch must keep the presenter's poses;
  the two branches are not interchangeable.

## G-09 — a client counts a brawler only once the authority has agreed with its state; keep the latch

- **Site:** `cpp/capi/OgbCapi.cpp`, `policyBodies`, the test that skips a brawler that is not yet latched and has no
  agreement (`authorityAgreed`).
- **Prohibition:** do not count a client's brawler in the terrain policy before `authorityAgreed` has a value for it, and
  do not drop the `backedSince` memory that keeps it counted after.
- **Consequence:** until a correction has fixed it, a client simulates a newly registered brawler from the origin (task
  55's finding). Counted there, it makes the origin's chunks late (`[Terrain.Late]`), asks the host for them, and can take
  slots a far spawn's chunks need (K = 8: chunk (8, 8) shares slot 0 with (0, 0)); on terrain higher than y = 0.06 it
  falls through the ground until the fix. Measured: one `[Terrain.Late]` at the origin per terrain_walk run without the
  test, and four per join at 100 and 144 Hz frames with a spawn at (400, 400) when an adopted or landed slot admits
  (F2). An adoption is not enough either: H1 and H2 (`OgbWorld-rationale.md` §5) leave the live state the placeholder's
  after one.
- **What breaks if it moves:** the applied window holds only the last `kSessionDisplayWindowTicks` ticks. `backedSince`
  keeps a brawler counted once it was seen agreed; with the window test alone, a brawler whose window held no agreeing
  slot in some frame (its landings disagreeing, or none for 64 ticks) would leave the policy for that frame, and every chunk it alone held that no body had come within G
  of for the evict delay would be removed in that frame (`staticStream::wanted`'s remove rule).

## G-11 — admit on the authority's agreement only: not on an adoption, a landing or a lineage pattern

- **Site:** `cpp/capi/OgbCapi.cpp`, `authorityAgreed`, the `AuthorityAgreedKeptPrediction` test.
- **Prohibition:** do not admit a client's brawler on an `AuthorityAdopted` slot, on any landed correction
  (`appliedCaptureRef` `Ref` or `Sentinel`), or on a lineage pattern (an adopted slot followed by replayed ones); and do
  not read any other provenance value than `AuthorityAgreedKeptPrediction`.
- **Consequence:**
  - **F2, measured:** the far-spawn case `OgbWorld.Session.AClientCountsItsBrawlerAtAFarSpawnAtHighFrameRates` fails with
    a landed-slot test (M-landed) or an any-authority-slot test (M-anyslot): four late chunks and the brawler counted at
    the origin, 7.4 to 8.6 m below it, in four of four runs at 100 and 144 Hz, because a frame reads the window `PA…`
    (adopted one tick back, the replay not yet run). It passes with this test, at the spawn with no late chunk.
  - **H1:** an adopted newest slot is the authority's state while the live state is still the placeholder's (a frontier
    landing in a Stall step).
  - **H2:** consume-all clears a newer-anchored brawler's anchor while its correction never reaches its live state
    (og-simulation's `docs/SimulationReconciliation-rationale.md` §11, "consume-all, as shipped"); its window reads
    `…A R R…`, the pattern rework 1's rule (G-10, retired) admitted. Task 75 pins it.
- **The interim reader, by ruling.** og-simulation fences the slot-provenance column: `SlotStateProvenance.h` FENCE 2
  (`:53-71`, no production reader, machine-checked) and its note that a reader outside og-simulation sits outside that
  check (`:90-91`). The lead's ruling of 2026-12-01 23:37 (Plan A) allows this one read of this one value, until **task
  11b** moves it to task 75's production query and removes every provenance name from this repository. What bounds H3
  meanwhile: og-simulation reaches og-brawler-bevy only through a pin move, and the pin move to task 75's source triggers
  task 11b. The argument is in `OgbWorld-rationale.md` §5, "The interim source".
- **What breaks if it moves:** the search must cover the whole applied window (64 ticks, more than the cache's 60 slots),
  so the newest agreed tick in it is the cache's newest agreed landing, the value task 75's query returns.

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

## §R — Retired ids

⛔ **An id is never reused.** A retired id may be named in prose; it may never again appear as a `⛔G-nn` tag.

### G-10 — RETIRED (task 11, rework 2): an adopted authority state counted once the tick after it was replayed

Rework 1's lineage rule, at the site `authorityAgreed` now holds: admit on `AuthorityAgreedKeptPrediction`, or on `AuthorityAdopted` that is
the newest tick or is followed by `Replayed`. It infers the live state's lineage from slot provenance, which H1 and H2
break (`OgbWorld-rationale.md` §5), and it read two values of a fenced column. Replaced by agreement (G-09, G-11). Run as
a mutant in rework 2, it passes both far-spawn cases, as expected: H2 needs two landings in one receive.
