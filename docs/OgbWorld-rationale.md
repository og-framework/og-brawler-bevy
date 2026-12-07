<!-- SPDX-License-Identifier: BUSL-1.1 -->
# Streamed terrain through the C ABI (task 11) and the anchored frame (task 13)

For `cpp/capi/OgbWorldStream.h`, the world parts of `cpp/capi/OgbCapi.cpp` and `include/og_brawler.h`,
`StreamingWorldHost` in `cpp/capi/BrawlerBevyTraits.h`, and the tests `cpp/capi/tests/OgbWorldTest.cpp`,
`cpp/capi/tests/OgbWorldSessionTest.cpp` and `cpp/capi/tests/OgbWorldSeamTest.cpp`. The C ABI's general rules are in
`OgbCapi-rationale.md`; its prohibitions, G-08, G-16 to G-18 and G-23 among them, in `OgbCapi-guards.md`.

<!-- lint-external-ref: impl/design_terrain_count/design.md -- the terrain-count design in the initiative's workspace, outside this repository -->

## 1. What it adds

A host streams heightfield chunks into the simulation of the authority and of every client, around the brawlers, under
rule R (design §7): a chunk enters only while no simulated body is within the guard distance G of it, and leaves only once
no body has been near for the evict delay. The pieces:

- **The batch policy** is og-sim's `StaticStreamPolicy` ledger (task 27), fed every frame with the peer's bodies and its
  teleport targets.
- **The doors** are og-simulation-jolt's `JoltTickWorldHost::queueStreamedBatch` and `queueStreamedRemove` (task 9),
  reached without any change to og-sim-session (§7).
- **The world identity** is mixed into og-net's 32-byte `buildIdentity`, so a peer with another world is refused at the
  handshake with `BuildMismatch` (design D12; §3).
- **The provider** stays the host's: og asks for chunk rectangles, the host offers chunks, and the C side recomputes each
  chunk's content hash and refuses a mismatch (§4).
- **The client's start** (task 76d): a client starts each brawler at the authority's position, once the batches around
  that position are applied, and holds them until the brawler is counted (§13).

## 2. The ABI, all of it additive

| Addition | Shape |
|---|---|
| statuses | `OGB_HASH_MISMATCH` (14), `OGB_NOT_WANTED` (15); task 13: `OGB_BAD_ANCHOR` (16), `OGB_WORLD_TOO_DEEP` (17), `OGB_BEYOND_ANCHOR_RANGE` (18) (§12) |
| constants | `OGB_HEIGHTS_F32`, `OGB_HEIGHTS_U16`; `OGB_MAX_TERRAIN_CELLS` 4096, `OGB_MAX_GRID_K` 16, `OGB_MAX_BODIES_PER_SLOT` 4 |
| `ogb_world_manifest` (144 bytes, with the `struct_size` + `abi_version` prefix) | the anchor (f64 ×3), the lattice origin x and z (f64), the u16 scale and offset (f64), the spacing, the cells per chunk, the height bounds, the encoding, K, the bodies per slot, the kill-plane margin, the three policy tick counts, `anchor_range_metres` (task 13: version 0's reserved 0, same bytes; 0 means the default, §12), and the provider's 32-byte identity |
| `ogb_world_chunk` (32-byte list element) | `cx`, `cz`, and the lattice rectangle `i0`, `j0`, `cols`, `rows` |
| `ogb_world_wanted` (32 bytes; was version 0's 8-byte reserved prefix) | the caller's `chunks` array, `element_size`, `capacity`, the out `count`, a reserved 0 |
| `ogb_world_released` (32 bytes, new) | the same shape |
| `ogb_world_offer` (80 bytes; was the 8-byte reserved prefix) | `cx`, `cz`, `cells`, `height_encoding`, `spacing`, `sample_count`, `heights_f32` or `heights_u16` with `u16_scale` and `u16_offset`, `holes` (null or one byte per sample, 0 or 1), the provider's `content_hash` |
| `ogb_counters` (80 → 104 → 112 bytes) | `chunks_added`, `chunks_removed`, `chunks_loaded`, `chunks_late`, `slot_collisions`, `offers_refused`; task 13: `anchor_range_crossings` and a reserved 0 |
| `ogb_world_manifest_init(manifest)` | fills the defaults (§5) |
| `ogb_world_identity(manifest, out[32])` | the world's identity (§3) |
| `ogb_peer_config_world_identity(config, manifest, out[32])` | the identity `ogb_peer_create_world` gives og-net |
| `ogb_peer_create_world(config, manifest, &peer)` | `ogb_peer_create` with a world: streamed terrain instead of the box floor |
| `ogb_peer_world_wanted(peer, wanted)` | the chunks the peer wants offered and holds no offer for |
| `ogb_peer_world_offer(peer, offer)` | offers one wanted chunk |
| `ogb_peer_world_released(peer, released)` | the chunks released during the last frame |
| `ogb_world_chunk_hash(offer, &hash)` | the C side's content hash of an offer |

**Why the manifest is not appended to `ogb_peer_config`.** `ogb_peer_config_init` writes the whole struct and takes no
size, so a version 0 caller's 204-byte config would be overrun by a library whose config grew. The manifest is its own
prefixed struct, and the world-taking functions are new. `ogb_peer_create` and `ogb_peer_config_identity` are unchanged: a
peer without a world keeps its floor and its identity bytes.

**The reserved placeholders.** `ogb_world_wanted` and `ogb_world_offer` held only their prefix in version 0, so a caller
built against version 0 passes `struct_size` 8. That size still returns `OGB_NOT_IMPLEMENTED`, as before; the full size is
served. A `static_assert` pins the first appended field of each at byte 8.

**Pointers in structs.** `ogb_world_wanted`, `ogb_world_released` and `ogb_world_offer` hold pointers, so the header asserts
a 64-bit target (`sizeof(void*) == 8`). The ABI is x86-64 (design A18; task 73 is Linux x86-64).

**The counters** accept 56, 80, 104 and 112 bytes. With 80, task 54's layout, or 104, task 11's, only those bytes are
written.

The refusal order is the ABI's (`OgbCapi-rationale.md` §3): handle, thread, pointers, prefix or element size, values, then
state. `ogb_peer_world_offer` checks the offer's shape (counts, encoding, pointers, finite heights, holes 0 or 1), then the
phase (`OGB_BAD_STATE` once stopped), then the world (`OGB_NOT_WANTED` on a peer without one), then the offer against the
manifest (`OGB_INVALID_ARGUMENT` for other cells, spacing bits, encoding, scale or offset bits, or a decoded height
outside the manifest's `min_height`..`max_height`, the bounds the default kill plane is measured from), then the hash
(`OGB_HASH_MISMATCH`, counted in `offers_refused` and logged), then whether the chunk is wanted and not offered yet
(`OGB_NOT_WANTED`).

## 3. The world identity

`ogb_world_identity` hashes, little-endian, floats as bit patterns: the magic `OGBW` and the version 1; the anchor; the
lattice origin; the spacing; the cells per chunk; the height bounds; the encoding; the u16 scale and offset; K; the bodies
per slot; the kill-plane margin; the provider's 32-byte identity. The 32 bytes are four FNV-1a 64 lanes, lane *k* hashing
the byte *k* followed by those bytes: og-terrain's `WorldManifest::identity` widening rule, and the ABI's own.

- **Not in it:** the three policy tick counts. They set G on this peer only; under rule R the entry tick is free. Since
  task 77b the combined identity carries their one shared consequence, the reserved set, so peers may differ in them only
  within one target ring (the reserved set, below). Nor `anchor_range_metres`: it refuses a start and counts crossings
  on this peer only, and changes no simulated value (§12).
- **The anchor is in it** (D12): a client whose anchor differs from the server's by one chunk is refused at the handshake
  with `BuildMismatch` (§12).
- **A zero, double or float, is written as +0** (`canonicalZero`), so a −0 anchor or origin component, height bound
  or kill-plane margin does not change the identity: og-brawler copies og-terrain's height bounds into the
  manifest unchanged, and a −0 there must not give a false `BuildMismatch`. The identity test shows −0 against +0 for
  `min_height`, `max_height` and `kill_plane_margin`.
- **The provider identity** is og-terrain's `WorldManifest::identity`: the anchor, the whole `TerrainLayout` with the seed,
  the generator version and parameter hash, the golden chunk, the slot scheme, the spawn points, the match area, the baked
  hashes and the game hash (`TerrainProviderContract.md` §8). og-brawler's `WorldConfig::from_manifest` copies it in.
- **Into og-net:** `worldIdentityOf` appends the magic `OGBW` and the world's 32 bytes to the config's identity bytes
  (`OgbCapi-rationale.md` §5) when a manifest is given, and nothing otherwise. A client whose terrain seed is off by one has
  another provider identity, so another build identity, and og-net's server refuses it with `BuildMismatch`.
- **The reserved set (task 77b): the combined identity's version 2.** After the world's 32 bytes, `worldIdentityOf`
  appends the reserved set (§5): its count R (`u32`), then each reserved key's `value` (`u64`, little-endian), ascending.
  It builds the set with `ogbWorld::targetSlotsOf(streamerSetupOf(config, manifest, StdTraits::makeStaticData()))`, the
  builder and inputs world creation uses, so a peer's identity names exactly the slots its streamer will use. The combined
  identity's version is 2 (`OgbCapi-rationale.md` §5): a pre-77b peer is refused at the handshake, on the floor-only
  identity too. `ogb_world_identity` and its version 1 do not change: it still holds no policy tick.
  - **The envelope.** R_t = (⌊G / span⌋ + 1) · span (§5) is the only way the policy ticks reach the reserved set. So peers
    whose ticks differ connect while ⌊G / span⌋ is equal, and are refused with `BuildMismatch` once it differs (when some
    target holds a cell). Both peers' `[Terrain.World] … reserved=` lines show why. With the shipped velocity writers
    (28.284 m/s at 60 Hz), the 20-tick window and the 0.96 m body radius, guardTicks = window + lead + margin + 2 · (lead +
    input delay) and G = 28.284 · guardTicks / 60 + 0.96:
    - 64 m chunks: guardTicks ≤ 133 (133 gives G 63.657 m, R_t 64 m; 134 gives 64.128 m, R_t 128 m);
    - 32 m chunks: guardTicks ≤ 65 (65 gives 31.60 m; 66 gives 32.07 m). At lead 6 and margin 4 that is an input delay of
      at most 11.
  - `OgbWorld.TheCombinedIdentityTakesTheReservedSetAndNotTicksWithinOneRing` pins it on 64 m chunks with one config
    point: margins 4 and 81 give equal bytes (14 keys each), 82 gives other bytes (28 keys), and `ogb_world_identity` is
    equal for all three.
  - It also closes a divergence older than 77b: peers whose R_t differed refused different toroidal images, silently.
- **The spawn points carry the terrain too.** A host that places them with og-brawler's `PeerConfig::spawn_points_on`
  puts their heights from its provider into the config identity. In a scratch build without the world identity, the
  seed-8 client of terrain_walk was still refused for its spawn points; with og-net's build identity left empty, it
  was admitted, and the scenario's per-chunk hash check failed on all 22 shared chunks (`Scenario-rationale.md` §8).

## 4. The provider flow, the same on the authority and a client

1. **Before the start.** The peer wants its start set: the chunks within the teleport-target radius of every target
   (merge M-3; task 27's ruling on F1), as the policy would add them with no body near. Since task 77b the targets are the
   sim's seeded spawn table (§9), so the start set is the table's cells: every reserved cell (§5) that the policy's
   candidate window lists. That window is `gridBatchesNear`'s, which misses a cell whose low edge is exactly R_t from a
   target; the reserved set's padded window keeps it (og-simulation's `StaticStreamPolicy-rationale.md` §4).
   `ogb_peer_world_wanted` lists them from creation on.
2. **The host** requests each listed rectangle from its `TerrainProvider`, polls, and offers each chunk with
   `ogb_peer_world_offer`. The C side recomputes og-terrain's content hash (`TerrainProviderContract.md` §7) over the
   offered form, F32 or U16, and refuses a mismatch. An accepted chunk is held, decoded to f32 (u16: offset + scale · u in
   f64, rounded once), until it is inserted or no longer wanted.
3. **The start.** `ogb_peer_start_session` returns `OGB_NOT_READY` until every chunk of the start set is offered, then
   queues them all before the session starts. Up to 48 are applied before the first step; the world host keeps at most 48
   outstanding (§7), so a larger start set finishes over the next steps, while no body has spawned near it yet. With no
   history yet, nothing can replay across them.
4. **Every frame**, after og-sim-host's frame, the peer plans with the ledger: removals first, then additions whose chunk
   is offered. An addition still waiting for its offer stays wanted. A chunk wanted while a body is already within G is
   late: it stays wanted, and it is not inserted until no body is within G (§6). `ogb_peer_world_released` lists the
   chunks removed, and the offered chunks no longer wanted, during the last frame.

The Bevy plugin runs steps 2 and 4's host half every frame before the peer's frame (`BevyOgBrawler-rationale.md` §10).

## 5. The policy and its inputs

- **G** is og-sim's `staticStreamGuard` over the brawler's velocity writers, read from the peer's static data at creation:
  the walk (`maxWalkSpeed`), the dash (`dashSpeed`), every hit reaction's knockback, the projectile-on-flinch launch, and
  the terminal fall (vertical); 60 Hz; the rollback window `TimeConfig::rollbackWindowHardCap` (20); the manifest's client
  lead, input delay and margin; the body radius `capsuleHalfHeight` (0.96 m).
- **The defaults** (`ogb_world_manifest_init`): lead 6, input delay 7, margin 4 ticks. Measured on terrain_walk over
  127.0.0.1 in five runs: the client's lead (prediction tick minus the last authority tick) was 4 ticks in 128 of 130
  five-second windows and 5 in two; its effective input delay 6 in all. With 6 and 7, G = 27.359 m (56 guard ticks). The `[Terrain.Horizon]` line
  reports both measures every 500 client frames, and the scenario check fails a run whose measure exceeds the configured
  one (`Scenario-rationale.md` §8).
- **The radii** are `staticStreamConfig`'s: R_load = G + the chunk's diagonal, here √(2 · span² + relief²) with the height
  bounds' relief (91.302 m for 64 m chunks and ±6 m bounds, so R_load = 118.660 m); R_evict = R_load + span; the
  teleport-target radius is G rounded up to whole chunks plus one (64 m); the evict delay is og-simulation-jolt's client
  ring depth, 22 ticks.
- **The target radius is derived, not chosen** (task 76d). `staticStreamConfig` gives R_t = (⌊G / span⌋ + 1) · span, and
  this repository never overrides it. So R_t − G lies in (0, span], and the start budget
  A_max = ⌊(R_t − G) / (v_max · Δt)⌋ (§13) is a sawtooth in G and in the chunk size. With v_max · Δt = 28.284 / 60 =
  0.4714 m per tick:

  | Case | R_t | A_max |
  |---|---|---|
  | shipped: G = 27.359 m, 64 m chunks | 64 m | 77 ticks |
  | the test kit's 32 m chunks (`terrainManifest`'s default), same G | 32 m | 9 ticks |
  | G = 63 m, 64 m chunks (a longer input delay, a tier, or a faster writer) | 64 m | 2 ticks |

  `ogbWorld::startBudgetTicks` computes it from the setup the streamer uses (`OgbWorld.TheStartBudgetIsComputedFromTheStreamersSetup`
  pins all three), and `[Terrain.StartLimit]` logs it at creation (§8).
  - **Raising R_t is not free.** It would be a new override here, and og-simulation's `staticStream::wanted` has one
    target radius for every target. So it would also grow every spawn target's held disc. Since task 77b those cells take
    reserved slots, not grid slots (below): a larger R_t no longer refuses their toroidal images, but it costs reserved
    slots, R grows towards the 4096 cap, and the reserved set is in the identity (§3).
- **The slots** (task 77b) are og-simulation's `ReservedGridSlotAssigner`, built once at creation by
  `ogbWorld::targetSlotsOf(setup)`: `reserveGridSlots` over the lattice's grid, `GridSlotAssigner{ K, 0 }`, the targets and
  R_t, the same float the policy compares with. The Streamer holds no other assigner, so every list it plans with gives a
  cell one slot.
  - **The reserved cells** are every cell some target can hold, `staticStreamNearestSquared(targets, cell) ≤ R_t²`
    (`wanted()`'s hold expression). The cell at index i of the ascending keys gets slot K² + i. The set is fixed for the
    session: the targets are the static table (§9), and 76d's start targets stay on their own setter (§13) and keep grid
    slots.
  - **Every other cell** keeps its toroidal slot, (cx mod K) + K · (cz mod K). So no chunk is refused because a static
    target holds its toroidal partner (the failure of gate 12's eviction run: a roaming brawler about 420 m from a spawn
    point met missing ground). Bodies, and 76d's transient start targets, still meet in grid slots (§11).
  - **The count** is K² + R slots. Each reserves `bodies_per_slot` body ids after the start statics, the same on every
    peer. One heightfield is one body. The stand-in, with its 8-point ring, has R = 8 and 72 slots. A config with one point
    on 32 m chunks has R = 14 (the point and the 7 authored points around the sim origin).
  - **The cap.** A world is refused with `OGB_INVALID_ARGUMENT` when K² + R exceeds 4096 slots (`kMaxStreamSlots`), by
    `validateWorldSlots`, right after `validateWorldRange` in both `ogb_peer_config_world_identity` and `ogb_peer_create_world`,
    so the two refuse alike. R grows as about π · (R_t / span + 1)² per target, and the manifest allows each policy tick up
    to 600 (G up to about 1.7 km) and the spacing has no lower bound. With one-cell chunks of 0.25 m and every tick at
    600, R_t is 1707.5 m and one target alone holds about 1.5 · 10⁸ cells. So it first runs a pre-check that needs no enumeration: for each target, with dy its height distance from the
    band (as the builder computes it) and r_h = √(R_t² − dy²), it refuses when π · (r_h / span)² > 4096 − K², in double.
    Every cell that meets the disc of radius r_h around the target lies within R_t of it, so a target reserves at least
    π · (r_h / span)² cells, and the pre-check refuses only a world the full count would refuse. Otherwise it builds the
    set and refuses when `slotCount()` > 4096. Measured (`OgbWorld.AWorldOfMoreThan4096SlotsIsRefused`): 5 cells of
    0.25 m (span 1.25), margin 5 (G 27.830, R_t 28.75) and the config point (20, 3, 20) reserve 4033 cells, so K = 7 gives
    4082 slots and is created, and K = 8 gives 4097 and is refused. A 1-cell, 0.25 m manifest with all three ticks at 600
    is refused by both calls in about 0.01 ms. Without the pre-check the same manifest did not return within 60 s.
- **The tick.** A client uses its display snapshot's prediction tick. An authority publishes no display snapshot
  (og-sim-session's `SessionDisplay::publishAfterBatch` is the client's), so its frame thread counts 60 Hz ticks of the
  steady clock from its start. The policy needs the tick only for the evict delay and the log lines; the streamer keeps
  it monotonic.
- **The bodies** (G-08). An authority feeds its presenter's poses. A client feeds every entry of its display snapshot,
  which is every registered brawler, at its newest simulated root position, from the first frame the snapshot lists it
  (task 11b); a started brawler whose displayed state is not yet within its start's reach is counted at its start
  (task 83, G-23, §13). `backedSince` holds the ids counted in the previous frame, each with the tick it was first
  counted at, so `[Terrain.Body]` is logged once when a body enters the policy; a brawler the snapshot no longer lists
  leaves the policy in that frame.
  - **Why counting from registration is sound.** A client starts every brawler at the authority's position, and only
    once every batch within R_t of that position is applied (task 76d, §13). The start target holds that disc until the
    first count, and the counted body holds it after, so the true body stays more than G from every batch that can
    still change while its age plus the ticks since its first integrate stay within A_max. Condition C (§13) covers the
    span until the authority's first fix reaches the live state; after it, the body is on a lineage the authority has
    fixed, whose error G budgets. The argument is §5.2 of task 76's design, in the initiative's workspace.
  - **History: the interims.** Before task 76d a client simulated a new brawler from an origin placeholder until its
    first authority state (task 55's finding), so task 11 kept it out of the policy: first on an adopted slot that was
    the newest or followed by replayed ones (rework 1, G-10), then once the authority had agreed with its state
    (rework 2, G-09 and G-11, read from og-simulation's fenced slot-provenance column under the lead's interim ruling of
    2026-12-01 23:37; `[Terrain.Body]`'s `agreed=` was the newest agreeing authority tick in the applied window, mid-drop
    at a join, not a landing). Task 76d removed the placeholder at its source, and task 11b removed the rule, its guards
    G-09 and G-11 (retired in `OgbCapi-guards.md` §R, beside rework 2's G-10) and every provenance name in this
    repository's code.

## 6. The heightfield

- A chunk becomes one `StaticHeightField`: `samplesPerSide` N + 1, the spacing, the f32 heights in og-sim's frame (each
  world height minus the anchor's Y, in double, narrowed once), the holes when any sample is one. Its translation is the
  lattice origin + c · N · s − A per axis, computed in double and narrowed once (`Lattice::chunkCorner`, §12), with no
  rotation or scale (task 8's builder refuses either).
- **The quantisation range is per shape** (task 8's ruling): the Jolt builder derives it from each chunk's own heights.
  The seam between two chunks is then about one float32 step at the surface's absolute height: under 0.1 mm only below
  about 1 km. A world whose height bounds reach beyond 1024 m from the anchor's datum logs `[Warning][Terrain.Seam]` at
  creation; the anchor rebases Y (§12).
- The shape is in the world category, blocking the six mapped categories, like the floor; its stable key is the batch key.
  The streamed config declares that one layer key, so og-tickdriver's `StreamedStaticSlots` accepts it.

## 7. Reaching the doors without a change to og-sim-session

og-sim-session's `SessionRuntime` holds the world host as a private member and forwards no door (task 9's notes §8 proposed
the forward with a `SessionOp` row). This task may not edit `extern/`, so the C ABI gives its traits a world host of its own:

- `ogbCapi::EngineTraits` is og-simulation-jolt's `StdJoltEngineTraits` with `WorldHost` = `StreamingWorldHost`, a
  `JoltTickWorldHost` subclass. og-sim-session instantiates its world host from the engine traits, so the session builds
  this one; og-brawler's composition and game are instantiated over the same traits.
- **Capture.** Its constructor takes the peer's `StreamedChanges` from a thread-local the C side sets around
  `StdSessionHost`'s construction in `ogb_peer_create`, and binds an owner-thread drain to it.
- **Configuration.** Its `build` shadows the base's and writes the peer's `StreamedStaticConfig` (the slots, the bodies
  per slot, the one layer key) into the config before building. Since task 77b the slots are the streamer's `slotCount()`,
  K² + R (§5): `streamedConfigOf(manifest, slots)` takes it at creation. og-tickdriver's `StreamedStaticSlots` keeps a state
  per slot and refuses a slot at or above the count, and og-simulation-jolt sizes `maxBodies` as the larger of 1024 and
  1 + the slot bodies + the start statics + slots · bodies per slot, so both see the reserved slots. The stand-in's
  `[SimHost.Stream] reserved slots=72 bodiesPerSlot=1 firstBody=49 layerKeys=1 maxBodies=1024`.
- **The owner thread.** The doors are the owner thread's: a client's frame thread (FrameBounded), an authority's runner
  (FreeRunning). The C side posts each change to `StreamedChanges` (a mutex and a list). The world host drains the list
  into the doors only on its owner thread: in its `lockForStep` shadow, which the runner calls before each step, and when
  the C side calls the drain on a client's frame thread after each frame.
- **The queue bound.** og-tickdriver's queue holds 64 changes and a full one is an `OG_CHECK`. The world host counts the
  changes it queued and, in its `applyStreamedStatics_Step` shadow, the count queued before each apply; it never has more
  than 48 outstanding (a `static_assert` ties 48 below 64). A burst larger than that waits in `StreamedChanges` for the next
  step.
- **The applied post count** (task 76d). `StreamedChanges::post` returns its running post count, from 1, and
  `postWorldReport` `OG_CHECK`s that it equals the change's index (the streamer numbers every change it emits, add or
  remove, in report order, from 1). After each apply, the world host stores the count it had queued before the apply in
  `StreamedChanges` (`noteApplied`, a release store), and a client's start gate reads it (`appliedPosts`, an acquire load).
  The two counts are the same count because there is one world host per `StreamedChanges` (its constructor `OG_CHECK`s
  it) and it drains the posts in post order. §13 says why release and acquire are enough.
- **The member order.** The world host holds a pointer to the peer's `StreamedChanges`, so `ogb_peer` declares it before
  the host (a `static_assert`).

A forward in `SessionRuntime` would make this subclass unnecessary; it is a product change for the lead to schedule.

## 8. The log lines

| Line | When |
|---|---|
| `[Anchor] world=(x,y,z) role=authority\|client range=…` | once, at creation, on every peer, the floor's included (`range=none`, anchor 0) (§12) |
| `[Terrain.World] role=… cells=… spacing=… origin=x,z heights=min..max encoding=f32\|u16 K=… slots=… bodiesPerSlot=… targets=… startSet=… killPlane=… reserved=…` | once, at creation; the origin and heights are world values, the kill plane is the sim frame's; `slots` is K² + R and `reserved` is R (§5; task 77b added `reserved=`) |
| `[Terrain.Target] index=… x=… y=… z=… held=…` | once per target, at creation, after the world line (task 77b): target i of the seeded table (§9), in the sim frame at `%.4f` like the sim's `[Ringout.spawnPoints]   slot i -> (…)` line, and `held`, the reserved cells within R_t of that target alone. `held=0` marks a target that holds no ground, such as an authored point far above or below the height band |
| `[StaticStream.Guard] …` | once, at creation: og-sim's guard line, every input and the radii |
| `[Terrain.Chunk] op=add\|remove coord=cx,cz slot=… hash=0x… tick=… nearest=…` | per change; `nearest` is the nearest counted body's distance to the chunk, −1 with none |
| `[Warning][Terrain.Late] coord=… slot=… tick=… nearest=…` | per onset of a late chunk |
| `[Warning][Terrain.SlotCollision] coord=… slot=… holder=cx,cz tick=…` | per onset of a refused chunk whose slot is held |
| `[Warning][Terrain.Offer] refused coord=… reason=hash offered=… recomputed=…` | per offer refused for its hash |
| `[Terrain.Body] simId=… counted tick=… x=… y=… z=… role=authority\|client` | when a body enters the policy (§5), at its sim-frame position; on a client that is the frame the brawler first appears in the display snapshot, the frame of its `[Terrain.Registered]`, and the position is the start's while the brawler is held (§13, G-23) |
| `[Warning][Terrain.StartHeld] simId=… tick=… x=… y=… z=… distance=… reach=…` | a client, once per start, in the first frame `ClientStarts::place` counts the brawler at its start because its displayed state is beyond the start's reach (§13): the displayed position, its distance from the start and the reach v_max · Δt · (age + 1), all in the sim frame; logged after the frame's `[Terrain.Body]` |
| `[Terrain.StartOwned] simId=… tick=… heldTicks=… distance=… reach=… expired=0\|1` | a client, once per held start, when the brawler is first counted where it is displayed: `heldTicks` since the hold began, `expired=1` when the age passed the start budget rather than the state coming within reach |
| `[Warning][Anchor.Range] simId=… distance=… limit=… tick=…` | per outward crossing of the anchor range by a counted body (§12) |
| `[Terrain.Horizon] lead=… inputDelay=… configuredLead=… configuredInputDelay=… tick=…` | a client, every 500 frames: the window's largest measures |
| `[Terrain.StartLimit] aMax=… target=… G=… vMax=… tickSeconds=… span=…` | once, at creation, immediately after the guard line: the start budget A_max and what it is computed from (§5, §13); a companion line, because the guard line is og-simulation's |
| `[Terrain.Start] simId=… authorityTick=… predictionTick=… ageAtGate=… budget=… x=… y=… z=… waitedFrames=… waitedSeconds=… applied=… needed=… posted=…` | a client, when the start gate approves a brawler: the approved authority state's tick, the display clock's prediction tick then (0 before the first snapshot), their difference (a lower bound of the age, 0 if negative), the budget, the start in the sim frame, how long the gate waited from its first call, the applied post count the gate compared with, the highest add index among the disc's batches not refused for a collision, and the post count then (§7, §13); an approval has needed ≤ applied ≤ posted |
| `[Terrain.StartReleased] simId=… tick=…` | a client, when `countBody` erases a brawler's start target at its first count (§13): `tick` is the count's |
| `[Terrain.Registered] simId=… tick=… authorityTick=… age=… budget=…` | a client, at a brawler's first appearance in the display snapshot: `tick` is the snapshot's prediction tick (an upper bound of the first integrate), `age` = tick − authorityTick, 0 if negative |
| `[Warning][Terrain.StartBudget] simId=… age=… budget=…` | with `[Terrain.Registered]`, when its age exceeds the budget; logged, never enforced |
| `[Warning][Terrain.StartUnder] simId=… coord=cx,cz` | a client, once per brawler and batch: a batch of the start's disc is refused for a slot collision, so the gate skips it and the brawler can start over no ground there |

og-simulation-jolt's own `[SimHost.Stream] reserved …` and `[SimHost.Stream] slot=… op=…` lines follow each world build and
each applied change.

## 9. The kill plane and the spawn points

- With a world and no kill-plane override, the game's kill plane is the world's minimum height minus `kill_plane_margin`
  (default 5 m), moved into the sim frame: minus the anchor's Y, in double, narrowed once (`simKillPlaneOf`). An override
  (`has_kill_plane`) is a world height and moves the same way. `BrawlerStdGame` rejects a spawn point at or below the plane
  plus its 1 m margin; the case `OgbWorld.Session.TheWorldsKillPlaneMarginReachesTheGame` sees it with a 0.5 m margin.
- The spawn points are the config's, in world metres (f32, the version 0 field), moved into the sim frame at creation
  (`simSpawnPoint`); og-brawler's `PeerConfig::spawn_points_on` places each a clearance above the provider's `height_at`.
  The standin's terrain_walk spawns 2 m above the rest height: that is the drop.
- **The stream's targets are the sim's seeded spawn table** (task 77b; task 77's ruling RQ-1 (i)). `spawnTableOf` calls
  og-brawler's `seedFromLevelPlacements` with the arguments `BrawlerRoster::seedSpawnPoints` uses: the game config's
  placements, the static data's authored table, and the kill plane (the game config's, else the static data's). So the
  targets equal the 8 slots the sim respawns to (`[Ringout.spawnPoints]   slot i -> …`), in slot order. The placements
  overwrite slots 0..n − 1 and the authored slots n..7 stay, so seeding an already seeded table gives the same table, and
  it does not matter whether the static data has been seeded yet.
  - A config point the kill plane rejects is not a target; its slot keeps the authored point.
  - A config with one point has 8 targets: the point and the 7 authored points around the sim origin (sim-frame heights
    1.2 to 2 m). A config with none has the 8 authored points. The stand-in passes 8 points, so its targets are its ring.
  - So a respawn and a first placement without a host placement land on reserved ground that is loaded all session.
    Before 77b the targets were the config's points, rejected ones included, and a config of fewer than 8 accepted points
    could respawn a brawler on an authored point that was never streamed.
  - `OgbWorld.Session.TheStreamTargetsAreTheSimsSeededSpawnTable` pins it (§10).

## 10. The tests

- `OgbWorldTest.cpp`: the content hash pinned to og-terrain's byte-layout value `0xabd8bb9f59bd2d33`, its holes, U16 and
  one-bit cases; the offer's refusals, a height above or below the manifest's bounds among them; every manifest field's
  refusal; the identity's fields, in and out; the start set,
  the start gating, `OGB_NOT_WANTED`, `OGB_HASH_MISMATCH` and its counter and line; the policy ticks and kill margin reaching
  the guard and world lines; the streamer loading ahead of a walk and evicting behind, a late chunk.
- **The reserved slots (task 77b),** in `OgbWorldTest.cpp`:
  - `OgbWorld.ARoamingBodyCrossesTheImagesOfTheSpawnRingsCellsWithNoRefusal`: the shipped shape (64 m chunks, heights
    −6..6, K = 8, G 27.359, R_load 118.660) with the stand-in's ring of 8 points of radius 3 around (55, 0, 58); one body
    walks +x at 8 m/s from (55, 0, 58) to x = 700, every wanted chunk offered each tick. On every tick each cell within G
    of the body is loaded, there is no collision onset and no counted collision, and at the end the 8 ring cells are loaded
    in slots 64..71 of 72.
  - `OgbWorld.TheStreamerHoldsTargetsInReservedSlotsAndNeverRefusesThem`: K = 2, one target at a cell centre of 16 m cells:
    the start set is the 9 cells around (0, 0), in slots 4..12, `reservedCount()` 9, `slotCount()` 13, and no onset.
  - `OgbWorld.AGridSlotCollisionBetweenBodiesIsStillRefusedAndCounted`: K = 2, no target, one body: at least one onset and
    one counted collision. Grid slots still refuse.
  - `OgbWorld.TheCombinedIdentityTakesTheReservedSetAndNotTicksWithinOneRing` (§3) and
    `OgbWorld.AWorldOfMoreThan4096SlotsIsRefused` (§5).
  - The changed pins: `ThePeerWantsTheTargetsChunksAndStartsOnlyWhenAllAreOffered` wants 14 chunks for one config point
    on 32 m chunks, (−2, −1), (−2, 0), (−1, −2), (−1, −1), (−1, 0), (−1, 1), (0, −2), (0, −1), (0, 0), (0, 1), (1, −2),
    (1, −1), (1, 0) and (1, 1), and adds 14; the world line of `ThePolicyTicksAndKillMarginReachTheGuardAndTheWorldLines`
    reads `K=5 slots=39 bodiesPerSlot=1 targets=8 startSet=14 killPlane=-8.500 reserved=14`.
  - Over UDP, `OgbWorld.Session.TheStreamTargetsAreTheSimsSeededSpawnTable` (§9) runs an authority on 32 m chunks three
    times: with one config point, line i of the 8 `[Terrain.Target]` lines equals the sim's slot i line; with an 8-point
    ring, the same, and the targets are the config's points (all slots `[level]`); with one point the kill plane rejects,
    no target is at it, and the 8 targets are the authored slots.
  - **Seen failing** (task 77b's notes, on a scratch copy of the tree): the Streamer without reserved keys (today's
    slots) fails the walk (first onset at x 329.4, a cell within G unloaded from x 420.733), the 9-cell start (5 onsets),
    the world-line pin and 76d's collided case (the spawn image collides again); the identity without the reserved set
    gives equal bytes for margins 81 and 82; the targets taken from the config's points (today's) give 1 target line
    against 8, keep the rejected point, want 9 chunks against 14 and change the world line; the cap's two comparisons
    disabled (today's: no cap) create K = 8 and accept the extreme manifest's identity; 77a's A5 mutant (every cell its
    own slot) gives the body-body case no onset.
- `OgbWorldSessionTest.cpp`, over UDP: a client drops 2 m onto the terrain at its spawn and rests 1.06 m above it on both
  peers, checked only after both `[Terrain.Body]` lines and 30 consecutive polls at rest on both peers (the presenter shows
  the client's placeholder now and then for about a second, before task 76d; a single poll was not enough, task 11's review F1); both load
  the same chunks with the same hashes; no late chunk, no collision, no refused change. A client at a spawn of (400, 400),
  beyond R_load plus a span from the origin, at paced 100 and 144 Hz frames, counts its brawler within 1 m of the spawn
  with no late chunk (`OgbWorld.Session.AClientCountsItsBrawlerAtAFarSpawnAtHighFrameRates`); the same far spawn at
  144 Hz with a local co-op joiner, joined from the client's frame hook once its primary is counted, counts both within
  2.5 m of the spawn with no late chunk (`OgbWorld.Session.AClientCountsTwoLocalBrawlersAtAFarSpawnAtHighFrameRates`).
  **The count rule, pinned** (task 11b, rework 1), in these two cases, the client's start case and the walked-off case
  (§13), on the observing client's own thread: the test's frame hook writes a frame-end marker after every client frame,
  and for every `[Terrain.Registered] simId=X` line the next line (after an optional `[Warning][Terrain.StartBudget]` for
  X) must be `[Terrain.Body] simId=X counted` with the same `tick=`, ending in `role=client`. So X is counted in its
  registration frame, after its registration line. Every `[Terrain.Body]` line on that thread ends in `role=client`; in
  the first three cases, which run `runFarSpawn`, every one on the authority's thread (recorded through its frame hook)
  ends in `role=authority`. **Seen failing** (task 11b's review mutants, named delay1, order_swap and role_swap there): a
  one-frame delay of the first count and `countBody` called before `noteRegistered` each fail all four cases, the next
  line being the frame-end marker or a chunk line; the two roles swapped fail all four, on the client's thread and, in
  the first three, on the authority's.
  The far-spawn cases' regex also requires the line to end in `role=client|authority`.
  **Seen failing** (task 11b): with the client's `startClientsAtAuthority()` removed in a
  scratch build, the run aborts at `noteRegistered`'s `OG_CHECK` (exit 3, no start recorded); with that check also made
  a silent return, both cases count the client's brawlers at the origin (x = z = 0, y = −0.003) with four late chunks, in
  six of six runs. Before task 11b the two cases pinned the admission rule instead (the retired G-11's M-anyslot and
  M-landed). A client whose
  world differs in one identity bit is refused with `BuildMismatch`. The kill-plane margin's effect. A hidden
  `[ogbWorldSurvey]` case prints the heights.
- **The client's start (task 76d, §13).** Unit cases on `Streamer` and `StartTargets`:
  `OgbWorld.TheStartGroundIsTheTargetDiscAndCountsOnlyAppliedAdds` (a start's disc offered one batch at a time, a corner
  batch last: `groundApplied` is false while any is missing or any add index exceeds the applied count),
  `OgbWorld.AStartDiscBatchRefusedForASlotCollisionIsListedAndSkipped` (64 m chunks, K = 8. Since task 77b a start
  found whose disc shares exactly one toroidal slot with a different batch of the spawn disc no longer collides, because
  the spawn disc's cells are reserved: the case checks that first. A second start target, the holder at (−288, 0, −288),
  off every reserved cell, is loaded, and a start found whose disc shares exactly one grid slot with a different batch of
  the holder's disc is refused there: that batch's onset is the only one, `collided` lists exactly it, and `applied` turns
  true once every other batch is added and applied, at `needed` and not one below),
  `OgbWorld.AStartTargetHoldsItsDiscUntilTheBrawlerIsCounted` (64 m chunks, K = 8, a start at (736, 0, 736) whose disc's
  slots are disjoint from the spawn disc's: no batch of the disc is removed and no onset is late from the first wait,
  through `evictDelayTicks` + 8 ticks of waiting, the approval and three frames with no bodies, to the count, where
  `counted` reports the erase once) and
  `OgbWorld.TheStartBudgetIsComputedFromTheStreamersSetup` (§5's table), and on `ClientStarts`,
  `OgbWorld.ARegisteredBrawlerIsForgottenOnlyOnceTheSnapshotDropsIt` (the forced order of §13: the roster leave a frame
  before the snapshot's absence gives no second first appearance and keeps the start until the absence; the two in one
  frame; an approved brawler not yet in the snapshot keeps its start; a brawler the gate never started appears without
  one) and `OgbWorld.AStartedBrawlerWhoseFirstDisplayedStateIsTheEmptySlotIsCountedAtItsStart` (task 83: `lc_coop_duel_2`'s
  start and empty-slot state, held at the start, then counted where displayed once within reach, and latched; the reach's
  edge on both sides; a hold that expires one tick past A_max; a start within reach of the origin; an id with no start,
  and one whose start the snapshot's absence dropped). Over UDP,
  `OgbWorld.Session.AClientStartsItsOwnBrawlerAtTheAuthoritysPositionOnLoadedGround` runs the far spawn on 64-cell chunks
  with a second client that joins and leaves: one `[Terrain.Start]`, `[SimHost.ClientStart]` and `[Terrain.Registered]`
  for the client's own brawler, the start within 1 m of (400, 400), its age within the budget, the budget equal to
  `[Terrain.StartLimit]`'s 77 and to the value recomputed from the guard line, no late chunk, and one
  `[Terrain.Registered]` for the leaver; needed ≤ applied ≤ posted at the start, and one `[Terrain.StartReleased]` for the
  own brawler after its first counted `[Terrain.Body]` (none for a leaver never counted).
  `OgbWorld.Session.AClientsGateWaitsForTheGroundOfABrawlerThatWalkedOffItsSpawn` runs 32-cell chunks with two spawns
  128 m apart in z: a first client walks its brawler 40 m along +x (it walks at about 1 m/s) and stops, and only then a
  second client joins at the other spawn, its own ground too far from the walked brawler's to load it and its slots
  clear of that disc's. For the walked brawler the joiner logs one `[Terrain.Start]` with `waitedFrames` > 0, the start
  within 0.5 m of the authority's pose, needed ≤ applied ≤ posted, at least one batch of the disc outside every spawn
  target's disc, an `op=add` of every disc batch before the start, no `[Warning][Terrain.StartUnder]`, and one
  `[Terrain.StartReleased]` after its first count; no late chunk anywhere. **Seen failing:** each unit case with its
  named mutant (the applied index ignored; a centre-distance set; a collided batch not skipped; `approve` erasing the
  target, 8 removes and a late onset; `counted` keeping the target; a fixed 64 m radius, 77 for 32 m chunks); the session
  case aborts with the client's direct add restored, and with `startClientsAtAuthority()` removed; the walked-off case
  fails with the gate's applied count taken as all (applied 2^64 − 1 > posted 21) and with the start not made a stream
  target (no start); both client session cases fail with `countBody`'s release deleted. The leave's mutant, the seen set and the start ticks dropped on the roster leave (in
  `ClientStarts::keepListed`), fails the forced-order case: a second first appearance and a lost start. The session
  case cannot see it on this build (§13).
- `OgbWorldSeamTest.cpp`, M-12: the brawler on a bare Jolt world with og-tickdriver's `StreamedStaticSlots`, four 32-cell
  chunks meeting at (0, 0) and two ahead. It stands on the corner for 60 ticks and walks 9 m along the shared edge x = 0.
  The control inserts all six before tick 1; five candidates insert the corner in reversed and shuffled orders and the two
  ahead at ticks 1, 100 and 300 (the brawler more than G from them). Every tick's synced state (og-sim's
  `writeCompositeToSyncedBuffer` over the brawler's state, the bytes its checksums use), Jolt's `liveStateHash` and the
  ground probe's hit (body, fraction) equal the control's on all 600 ticks. **Seen failing:** swapping the slots of (0, 0)
  and (−1, 0) moves the corner's ground hit from body 56 to 49 on all 600 ticks.

## 11. Known limits

- **The liveness gap, closed by tasks 76d and 11b** (the review of `impl/design_terrain_count/design.md`, change 1).
  Under the agreement rule (§5, history), a brawler first seen where its client had no terrain fell between landings,
  so every landing disagreed with the authority's state: it was never agreed, never counted, and its ground was never
  wanted. A late joiner or a reconnecting client could hit it for a remote brawler more than the target radius from
  every spawn point and more than R_load from every counted body. Task 76d starts every brawler at the authority's
  position, only once the batches within R_t of it are applied, and makes the start a stream target from the gate's
  first call; task 11b counts it from registration (§13). What remains is the start's own condition C (§13), and a
  batch of the disc refused for a slot collision, which the gate skips and logs (`[Warning][Terrain.StartUnder]`).
- **Grid-slot refusals remain for bodies and for transient and moving targets** (task 77's ruling, Q5; task 40 owns
  the class). The reserved slots (§5) remove only the refusals a static target causes. At K = 8 and the shipped G, task 77's
  design §0 gives, each less up to one cell: bodies that have moved collide from a spread of 146.7–210.7 m; bodies that
  have only stood, 210.7–274.7 m; a body against a transient start target (76d, §13) or a moving target (task 28),
  265.3–329.3 m. A start target lives only until its brawler is counted (§13), and the gate skips a batch refused for a
  collision and logs `[Warning][Terrain.StartUnder]`.
- **An authored fallback point can hold no ground.** The table's authored points stand 1.2 to 2 m high in the sim frame;
  in a world whose terrain near the anchor is far from that datum they hold no cell, and a respawn there is wrong anyway.
  `[Terrain.Target] … held=0` shows it. A host passes 8 points, as the stand-in does.
- **A world spawn point is an f32.** `ogb_peer_config` cannot grow (§2), so a spawn point and the kill-plane override
  arrive as f32 world metres: at 30 km one f32 step is 2 mm, at 100 km 7.8 mm. The move into the sim frame is exact from
  there; the spawn sits within that step of the value the host meant.
- **The authority's tick is wall-clock**, not its step count (§5).
- **No dash.** og-brawler's input has no dash (its `dashSpeed` is static data only, and the input packaging lists dash as a
  post-v1 flag), so terrain_walk walks every edge at the walk speed of 1 m/s.

## 12. The anchored frame (task 13)

The simulation runs in a frame whose origin is the manifest's anchor A, f64 world metres: sim = world − A. Every crossing
between the two goes through og-sim's `WorldAnchor` (task 27): the subtraction and the addition run in double, and a sim
value is narrowed to f32 once. Nothing chooses A: it is the manifest's, 0 by default, and the host sets it the same on
every peer (the standin's `--anchor`).

**The API.**

- `ogb_world_manifest::anchor` (f64 ×3, unchanged in place). X and Z are whole chunks from the lattice origin, Y is an
  integer datum, every component finite and within 2^24 m (and so is each offset from the origin), else
  `OGB_BAD_ANCHOR` (16), from `ogb_world_identity`, `ogb_peer_config_world_identity` and `ogb_peer_create_world`. Within
  2^24 m every integer is exact in f32, which is what keeps a chunk-aligned offset exact. The decision is og-sim's
  `worldAnchorRange::checkAnchor` (task 31 lifted it from here; task 31b deleted the copy); any fault it names is
  `OGB_BAD_ANCHOR`.
- **The park height.** A manifest whose minimum height lies more than 500 m below the anchor's datum
  (`min_height − A.y < −500`) is refused with `OGB_WORLD_TOO_DEEP` (17). 500 m is the presenter's park snap,
  `Game::kParkSnap` (−0.5 · `kParkHeight`), read from the game type, so the check moves with it. A parked body (a pooled
  projectile) sits at the sim frame's (0, −1000, 0) (og-brawler's `brawlerProjectileSimulation::kParkHeight`), and the
  presenter snaps, rather than blends, a move longer than 500 m (og-sim's `RenderInterpolationParams::snapDistance`);
  parking and unparking draw no streak only while a live body stays more than 500 m from the park height, above −500 m
  in the sim frame. The check is on the minimum height as the criterion states, not on the kill plane `min − margin`:
  with the default 5 m margin a body can fall up to 5 m below −500 m before ring-out.
- **The anchor range.** `ogb_world_manifest::anchor_range_metres` (f32, byte 108, version 0's `reserved0`) is the limit;
  0, every version 0 caller's value, means the default 4000 m (og-sim's `worldAnchorRange::kDefaultRangeMetres`), which
  `ogb_world_manifest_init` writes. Non-finite or
  negative is `OGB_INVALID_ARGUMENT`. Task 14 sets it. It is not in the identity (§3).
  - **At start:** a config spawn point farther than the limit from A (3-D distance in the sim frame, strictly: a point
    exactly at the limit is inside) refuses `ogb_peer_create_world` and `ogb_peer_config_world_identity` with
    `OGB_BEYOND_ANCHOR_RANGE` (18). The decision is og-sim's `worldAnchorRange::firstBeyond` over the spawn points. og-brawler's
    `WorldConfig` refuses the same for og-terrain's manifest spawn points and match area (its centre's distance plus its
    radius), which the C manifest does not carry: in `from_manifest`, `identity`, `PeerConfig::identity` and
    `Peer::create` (`WorldConfig::reach_metres`).
  - **While running:** each frame, every counted body (§5) is measured; a body that crosses outward is counted in
    `ogb_counters::anchor_range_crossings` and logged once, `[Warning][Anchor.Range] simId=… distance=… limit=… tick=…`.
    It is not refused. A body that comes back inside and crosses again is logged again; a body that drops out of the
    counted set and reappears beyond the limit is a new crossing (og-sim's `worldAnchorRange::Crossings`, a per-frame map like
    `backedSince`'s rebuild).
- `ogb_peer_anchor(peer, out[3])` returns A (0 for a floor peer).
- `[Anchor] world=(x,y,z) role=… range=…` is logged at creation on every peer, before the world lines.

**The conversions, and where each happens.**

| What | Direction | Where |
|---|---|---|
| a chunk's translation | world → sim | `ogbWorld::Lattice::chunkCorner`: the corner in double, then `WorldAnchor::toSim` (Y at the datum, so 0) |
| a chunk's heights | world → sim | `Lattice::simHeight`, per sample, in `heightFieldBatch` |
| the policy's grid (origin, height bounds) | world → sim | `Lattice::grid`, from `chunkCorner(0, 0)` and `simHeight`; so the policy's distances, G and the radii are measured in the sim frame, where its bodies are |
| the spawn points (game placements, the policy's targets) | world → sim | `simSpawnPoint`, in `gameConfigOf`; `streamerSetupOf` takes the targets from the seeded table built over those placements (`spawnTableOf`, §9) |
| the kill plane, default or override | world → sim | `simKillPlaneOf` |
| the seam check's reach | world → sim | `logWorldStart`, through `simHeight` |
| a pose's `world` | sim → world | `ogb_peer_poses`: `WorldAnchor::toWorld(local)`, f64 |
| the anchor-distance checks | in the sim frame | `validateWorldRange` through `worldAnchorRange::firstBeyond` (start), `worldAnchorRange::Crossings::frame` (running) |

The C side does not narrow a world coordinate to f32 before the subtraction, nor build a pose's `world` without the
anchor in double (G-12 and G-13 in `OgbCapi-guards.md`). The Bevy plugin
reads `ogb_pose::world` as its `DVec3` (`BevyOgBrawler-rationale.md`), and the standin traces and checks in world metres,
so `tools/scenario/terrain_check.py` is unchanged.

**The test anchor and P** (merge M-5). The test anchor is (29952, 0, 29952): 468 chunks of 64 m. terrain_walk runs there
with `--anchor 29952,0,29952`, its spawn centre moved with it, and SeededTerrain 7 sampled at those world coordinates.
TiledTerrain's period P must divide 468 = 2² · 3² · 13 so that the chunks at the anchor repeat the origin's; **P = 3**,
the period og-terrain's own tests and its conformance row already use. og-brawler's
`a_tiled_period_that_divides_468_repeats_the_origin_chunks_at_the_test_anchor` checks chunk (468 + c) equals chunk c for
c in ±2 on both axes with P = 3, and differs with P = 5.

**The tests.**

- `OgbWorldTest.cpp`: `AnAnchorThatIsNotChunkAlignedIntegerMetresIsRefusedWithBadAnchor` (aligned anchors up to ±99 968 m
  with Y 0, −3 and 250 accepted on all three entry points; x or z off the grid, a fraction, NaN, ±∞ and beyond 2^24 m
  refused; alignment counted from the lattice origin and the spacing; an anchor at 0 with the lattice origin
  −(2^24 + 64) m refused, at −2^24 m accepted);
  `AWorldWhoseMinimumHeightLiesMoreThan500MetresBelowTheAnchorsDatumIsRefused` (−500 accepted, −500.25 refused, and the
  same at datums 492/493 and −500); `ASpawnPointBeyondTheAnchorRangeIsRefusedAtStart` (a 30 km anchor on a map at the
  origin; the default, 0 → 4000, and set limits); `ChunkOffsetsAreExactInFloatWithin64ChunksOfAnAnchorUpTo100Km` (anchors
  0, ±29 952, ±99 968; every corner of ±64 chunks equals the double offset exactly, with spacing 1 and with spacing
  1 + 2⁻¹⁶, whose world corners are not f32-exact; with spacing 1 the policy grid's bounds equal the corners);
  `APoseRoundTripsWorldToSimToWorldWithinOneUlpOfTheSimValue`; `HeightsAndTheGridAreRebasedOnTheAnchorsDatum`;
  `TheAnchorRangeCountsEachOutwardCrossingOnce`;
  `AtTheAnchorRangeBoundaryThePointAtTheLimitIsInsideAndOneMetreFartherIsBeyond` (task 31b: at the default, 4000 and
  100 m, on +X, −Z and +Y, limit − 1, the limit and a 3-4-5 diagonal at the limit are accepted at start and
  limit + 1 is refused; the running check counts only the bodies at limit + 1, each at distance limit + 1).
- `OgbWorldSessionTest.cpp`: `AtAnAnchorAClientDropsOntoTheTerrainAndPosesComeOutInWorldMetres` at (29952, 0, 29952) and
  (−99968, 3, 99968): the drop and rest of §10 in the sim frame, `world == A + local` (in double) for the own pose on both
  peers, the two `[Anchor]` lines; `AWalkingBrawlersWorldPositionIsItsLocalOnePlusTheAnchorInDouble` (at −99 968 m the
  client walks, and every applied own pose, most with an x finer than f32's world step there, has `world == A + local`);
  `ThePeerReportsItsAnchor`; `AClientWithADifferentAnchorIsRefusedAtTheHandshake`
  (+64 m in X: `BuildMismatch`, and the two `[Anchor]` lines differ);
  `ABrawlerThatRoamsBeyondTheAnchorRangeIsCountedAndLoggedOncePerCrossing` (a 30 m range, the client walks out: one
  crossing on each peer, the client's counter 1).
- `OgbCapiValidationTest.cpp`: `CountersTakeTheTerrainGateSizeAndFillOnlyItsFields` (104 bytes).
- og-terrain's `manifest.rs`: `a_negative_zero_hashes_as_positive_zero` (§3's +0 rule, now also og-terrain's: every f64
  and f32 of `WorldManifest::bytes` is written as `value + 0.0`).

## 13. The client's start (task 76d)

A client starts each brawler at the authority's position, and only on ground it has applied (the Backlog's task 76,
Option 4). og-sim-net holds each listed, unregistered brawler's newest authority correction (task 76a); og-sim-host's
Std client adopts a roster entry only on a held state that its caller's gate accepts, and starts the brawler from exactly
that state (task 76b, `startFromAuthority`); og-brawler writes the start teleport (task 76c, `authorityStartOf`). This
repository turns the switch on and supplies the gate.

- **The switch.** Every client peer calls `startClientsAtAuthority()` at creation, before open: og-sim-host requires it
  before `startSession`, since the held copies begin at the attach the start makes. There is no ABI switch: the reference
  for a comparison is the pin before task 76d, and since task 11b "off" is not a sound mode: a client counts every
  brawler from its registration (§5), which is sound only for a brawler started on its applied disc.
- **The own brawler** is adopted like every other entry (`OgbCapi-rationale.md` §6, G-18).
- **The gate** (`gateClientStart`, G-16), called by `adoptRoster` for each listed entry not yet known, with the held
  state and its tick:
  1. a peer without a world accepts at once;
  2. the start is `authorityStartOf(state)`: the pending teleport target if one is pending, otherwise the position;
  3. `StartTargets::noteWaiting` makes the start a stream target, so this frame's plan wants its disc;
  4. `Streamer::groundApplied(start, appliedPosts)` tests exactly the batches `gridBatchesNear` finds within R_t of the
     start, the streamer's own target set, so the distance is og-simulation's nearest-point test. A batch the policy
     refused for a slot collision is skipped and logged (`[Warning][Terrain.StartUnder]`); every other batch must have
     been added with an index at or below the applied post count (§7). "Applied" means the step processed the change:
     a refused add (og-tickdriver's `RefusedSlotOccupied`) counts too, so the gate assumes the step refuses none. That
     is rule R's own invariant, and og-simulation-jolt logs each refusal (`[SimHost.Stream] … reason=…`);
  5. if any fails, it refuses, and og-sim-host logs its waiting line every 2 s. **There is no timeout:** a start without
     ground is unsound;
  6. otherwise it approves the target (`StartTargets::approve` freezes it at the start), records the approved tick and
     logs `[Terrain.Start]`, with the applied count it compared, the disc's highest add index (`GroundCheck::needed`)
     and the post count then (`StreamedChanges::posts`).
  After `adoptRoster`, `keepListedStarts` drops the targets, waits and logged batches of ids the roster no longer lists,
  and hands the targets to the streamer (`setStartTargets`), so this frame's `serviceWorld` plans with them.
- **The start target's lifetime: from the gate's first call to the plan after the brawler is first counted.**
  `countBody` erases it (G-17) and logs `[Terrain.StartReleased]` when `StartTargets::counted` reports an erase, and the
  erase takes effect at the next frame's `setStartTargets`, so one plan sees both the body and the target. This closes the "unguarded window before admission" of the terrain-count design's review
  for a started brawler: between the gate and the first count, the target keeps every batch of the disc in use
  (`staticStream::wanted`'s in-use test), where without it they would age out after `evictDelayTicks` (22). Since task
  11b a brawler is counted in the frame it first appears in the display snapshot, so its target is in that frame's plan
  and gone from the next.
- **The disc argument.** Let A_max = ⌊(R_t − G) / (v_max · Δt)⌋ (§5).
  - At registration every batch within R_t of the start p_s is applied (the gate), and it stays loaded: the target holds
    it until the first count, and after that the counted body does, since the disc's batches lie within 2 · R_t − G =
    100.6 m of the body, less than R_evict (182.361 m).
  - So the nearest batch that can still change is at least R_t from p_s. The true body is within
    v_max · Δt · (age + t) of p_s at t ticks after its first integrate, where age is that tick minus the approved state's
    tick. So while age + t ≤ A_max, every batch that can change is at least G from the true body: rule R's own bound.
  - **Condition C:** age + lineage ≤ A_max, where lineage is the ticks from the first integrate until the first authority
    fix reaches the live state. After the lineage, the body is on a lineage the authority has fixed, whose error G
    already budgets.
  - **The numbers**, for N brawlers at K = 1: age + lineage ≈ 2 · lead + 2 · RTT + 3 · N + 1 ticks. With lead 3 and
    N = 8, C holds under the shipped G for an RTT up to 23 ticks (383 ms). These are bounds: a brawler standing at a
    spawn point moves about 0 m.
  - **What would break C:** an RTT beyond about 380 ms, a write rotation slower than one brawler per tick, or a G or chunk
    size that puts R_t − G below v_max · Δt · (age + lineage). `[Terrain.StartLimit]` shows the last one at creation.
  - **How it is checked:** `[Terrain.StartLimit]` logs A_max once, and `[Terrain.Registered]` logs each start's upper-bound
    age; tasks 20 and 58 check age + lineage per start from the logs. Nothing refuses on it (logged only, the lead's ruling
    R-Q4 on task 76).
- **The first displayed state (task 83, G-23).** The display snapshot lists each brawler's live state
  (`fillSimulationDisplaySnapshot` copies `getAllState()`), and in the frame a started brawler first appears that state
  can be the sim origin, though its start put it at p_s.
  - **The cause, in og-simulation (gate 58's F1).** The start writes the brawler's state but no slot of its correction
    cache. If a resimulation runs in the step the start is applied in (another brawler's correction diverged),
    `SimulationReconciliation::prepareResimAll` finds no slot of the new brawler at the anchor and leaves its state, and
    `applyResimAll` then restores the slot at the cache's `getPredictionTick()`. With no slot written that is tick 0, and
    `getCacheIndex(0)` finds slot 0, because the cache fills `m_tickBuffer` with 0; the slot's `SlotStateProvenance::Empty`
    is the only mark of an unwritten slot, and `applyResimAll` does not read it. So the value-initialised state replaces
    the start, and the step integrates it once: (0, −0.003, 0). Only a correction of that brawler takes its state off
    that lineage. The client's simulation itself is wrong for those ticks, and its presenter shows the brawler at the
    origin too (5 or 6 trace samples, about 80 ms, in gate 58's runs). This repository corrects only the policy's
    input (the user's scope ruling of 2026-12-03), and the core cause is recorded for a follow-up.
  - **Measured:** in gate 58's kept, dry and seen-failing runs, 15 of 485 first client counts of a started brawler read the
    origin, and each followed a `[Resim.Apply] id=N tick=0 found=1` line for the same brawler in the same step; no other
    first count did. The other 470 lay at most 0.017 m from their start, within v_max · Δt · age; so did all 36 in gate
    21's and task 20's runs, none at the origin.
  - **The rule** (`ClientStarts::place`, called before each count). A started brawler is counted at p_s until its
    displayed state lies within v_max · Δt · (age + 1) of p_s, with age the snapshot's prediction tick minus the approved
    state's tick; from then on it is counted where it is displayed. The true body is within v_max · Δt · age of p_s (the
    disc argument above), so a state outside that reach is not on the start's lineage. The one tick more is a margin of
    v_max · Δt (0.471 m) for a body moved other than by its velocity.
    - Counted at p_s, the brawler is still counted from its registration (one `[Terrain.Body]` at its
      `[Terrain.Registered]` tick), its start target is still released by that count (G-17), and the counted p_s holds
      R_load around the start, which covers the true body's G-disc while age ≤ A_max.
    - A hold ends when the age passes A_max, where the disc argument ends: the brawler is then counted where it is
      displayed (`[Terrain.StartOwned] … expired=1`), so no hold outlives the budget.
    - A start within v_max · Δt · (age + 1) of the origin counts the origin state, which is within the same bound.
- **A brawler that moves while it waits.** Each frame's gate call moves the target to the newest held state, so the disc
  follows the authority's brawler. The disc shifts by at most v_max · Δt = 0.471 m per tick, so a new 64 m batch enters it
  at most once per about 136 ticks per axis, and the gate opens whenever producing and applying a batch takes under about
  2.3 s. The provider contract's own bound (`TerrainProviderContract.md` §12, A11) is tighter.
- **The age, measured** (the session case, 100 Hz frames): the second client's brawler was approved at authority tick 88
  with the display clock at 91 (`ageAtGate=3`) and first appeared in the snapshot at tick 92 (`age=4`). The client's own
  brawler is approved before the client's first display snapshot (`predictionTick=0`) and first appears at prediction tick
  1 against authority tick 4 or 5: at the session's start the client's clock has not yet led the authority's, so its age
  reads 0. Tasks 20 and 58 measure at a converged clock.
- **The registration lines and the leave.** `ogbWorld::ClientStarts` holds the frame thread's per-brawler start
  bookkeeping, apart from the targets, and keeps two lifetimes:
  - **the roster's:** the gate's wait (from its first call, for `[Terrain.Start]`'s waited frames and seconds) and the
    batches logged by `[Warning][Terrain.StartUnder]`. `keepListed`, called after `adoptRoster`, drops them for ids the
    roster no longer lists, and `approve` ends the wait;
  - **the snapshot's:** the start `approve` records (its tick and position, and `place`'s hold since task 83) and the
    set of ids seen in the display snapshot. `policyBodies`
    asks `appeared` for each id in the snapshot and logs `[Terrain.Registered]` at its first appearance, after an
    `OG_CHECK` that the gate recorded its start: every client brawler is started by the gate. `keepPresent` drops an id's
    seen mark and start only once the display snapshot no longer lists it, never on the roster leave. The snapshot
    can list an id until its unregister reaches the step thread, and a drop on the leave would meet the id again as a
    first appearance and abort the client.
  - **Why the check is not in the class:** `OgbWorldStream.h` is compiled into `og_brawler_capi`, where `OG_CHECK` is live
    (`OG_CHECKS_LIVE`), and into the test executable, where it is an `assert` that Release removes. An `OG_CHECK` in an
    inline function of the header would give that function two bodies in one executable, and the linker keeps one. So
    the header has no `OG_CHECK`: `appeared` reports the start or its absence, and `OgbCapi.cpp` checks, as it checks
    `startBudgetTicks`' preconditions at `createPeer`.
  - **Measured:** on this build the roster leave and the snapshot's drop reach the frame thread in the same frame. og-sim-net's
    client removes a roster entry and calls the session's registered-removed handler in the same drain
    (`SimNetLinkClientHost::onRosterRemoved`), so a temporary probe saw the two in the same frame in 4 of 4 remote leaves
    and 4 of 4 local co-op leaves. So the leave's mutant (the drop moved to the roster leave) passes the session case.
    The unit case `OgbWorld.ARegisteredBrawlerIsForgottenOnlyOnceTheSnapshotDropsIt` drives the other order on
    `ClientStarts`, the roster leave a frame before the snapshot's absence, and fails under the mutant.
- **The threads.** The gate, the targets, `ClientStarts` and every map above are the client's frame thread's. The one
  cross-thread value is the applied post count: the world host stores it after each apply, on the thread that applies
  streamed statics, with release; the gate loads it with acquire. Nothing else is published through it: the gate only
  compares it with the streamer's add indices, which the frame thread wrote itself. It is monotonic, and the value
  stored is the count queued before the apply, so it never runs ahead of what is applied. A stale read only delays an
  approval by a frame.
- **Task 24's placement contract, proposed** (the user rules; the lead's ruling R-Q3 on task 76). A host placement or
  teleport target must lie within R_t of a declared stream target, or within R_load − G of another registered brawler's
  position. Both peers share those terms, so a client can hold the ground of any start the authority may make.
