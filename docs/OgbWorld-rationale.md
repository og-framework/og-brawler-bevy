<!-- SPDX-License-Identifier: BUSL-1.1 -->
# Streamed terrain through the C ABI (task 11) and the anchored frame (task 13)

For `cpp/capi/OgbWorldStream.h`, the world parts of `cpp/capi/OgbCapi.cpp` and `include/og_brawler.h`,
`StreamingWorldHost` in `cpp/capi/BrawlerBevyTraits.h`, and the tests `cpp/capi/tests/OgbWorldTest.cpp`,
`cpp/capi/tests/OgbWorldSessionTest.cpp` and `cpp/capi/tests/OgbWorldSeamTest.cpp`. The C ABI's general rules are in
`OgbCapi-rationale.md`; its prohibitions, G-08, G-09 and G-11 among them, in `OgbCapi-guards.md`.

<!-- lint-external-ref: impl/design_terrain_count/design.md -- the terrain-count design in the initiative's workspace, outside this repository -->
<!-- lint-external-ref: newestAgreedLandingTick -- task 75's planned og-sim-session query, not yet in the pinned extern/ tree; task 11b reads it -->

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

- **Not in it:** the three policy tick counts. They set G on this peer only; under rule R the entry tick is free, so peers
  may differ in them, as they may in the co-op fields. Nor `anchor_range_metres`: it refuses a start and counts crossings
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
- **The spawn points carry the terrain too.** A host that places them with og-brawler's `PeerConfig::spawn_points_on`
  puts their heights from its provider into the config identity. In a scratch build without the world identity, the
  seed-8 client of terrain_walk was still refused for its spawn points; with og-net's build identity left empty, it
  was admitted, and the scenario's per-chunk hash check failed on all 22 shared chunks (`Scenario-rationale.md` §8).

## 4. The provider flow, the same on the authority and a client

1. **Before the start.** The peer wants its start set: the chunks within the teleport-target radius of every spawn point
   (the targets, merge M-3; task 27's ruling on F1), as the policy would add them with no body near. `ogb_peer_world_wanted`
   lists them from creation on.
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
- **The slots** are the toroidal grid, K × K, slot (cx mod K) + K · (cz mod K); each reserves `bodies_per_slot` body ids
  after the start statics, the same on every peer. One heightfield is one body.
- **The tick.** A client uses its display snapshot's prediction tick. An authority publishes no display snapshot
  (og-sim-session's `SessionDisplay::publishAfterBatch` is the client's), so its frame thread counts 60 Hz ticks of the
  steady clock from its start. The policy needs the tick only for the evict delay and the log lines; the streamer keeps
  it monotonic.
- **The bodies** (G-08, G-09, G-11). An authority feeds its presenter's poses. A client feeds its display snapshot's newest
  simulated root position of each brawler, and counts a brawler only once **the authority has agreed with the client's
  own state of it** (`authorityAgreed`): some tick in the applied window holds a correction whose verdict was "the
  prediction was correct". Once counted, `backedSince` keeps it counted.
  - **Why a rule at all.** Before its first authority state, a new brawler's state on a client is a placeholder at the
    origin (task 55's finding). Fed to the policy, the placeholder makes the origin's chunks late, asks the host for
    them, and on terrain above y = 0.06 falls through the ground for the second it lasts. Measured with presented poses,
    then with "any slot that met the authority": one `[Terrain.Late]` at the origin per terrain_walk run (60 Hz frames, a
    spawn whose start set covers the origin).
  - **Why agreement, not adoption.** An adopted correction says something about a cache slot; the policy reads the live
    state. Three ways the live state stays the placeholder's after an adoption (`impl/design_terrain_count/design.md` §3,
    in the initiative's workspace):
    - **F2, measured.** Above 60 Hz frames a client frame can read the window as `PA…`: adopted one tick back, the replay
      after it not yet run. Rework 1's "any slot that met the authority" counted the falling placeholder at x = z = 0,
      7.4 to 8.6 m below the origin, with four late chunks at a spawn of (400, 400) (`OgbWorld.Session.AClientCountsItsBrawlerAtAFarSpawnAtHighFrameRates`,
      four of four runs; found by the review).
    - **H1, an analysis result.** A correction landing on the frontier in a step that allocates no new frontier slot (a
      Stall) leaves the newest slot adopted while the live state is still the placeholder's, until the frontier moves.
    - **H2, consume-all.** With two or more brawlers on a client, one resim restores every brawler at the minimum
      pending anchor. A brawler whose own first adoption is newer is replayed from its older placeholder slot, through its
      protected adopted slot, which is never loaded; its anchor is still consumed (og-simulation's
      `docs/SimulationReconciliation-rationale.md` §11, "consume-all, as shipped"). Its window then reads `…A R R…` while
      its live state is the placeholder's. Rework 1's rule (G-10, retired: adopted and newest, or adopted and
      followed by replayed) admits it; task 75 pins H2 deterministically.
    - **H3.** "Adopted, then replayed" depends on og-simulation's replay write discipline, which its own fence test
      cannot see an external reader of.
  - **Why agreement is immune.** An agreeing landing keeps the client's own value in the slot: the authority certified
    it. A placeholder trajectory is certified only if it really coincides with the authority's state, and then it is
    right. Under H2 the brawler's next landing disagrees, so it waits for a real fix and a later agreeing landing.
  - **The admission delay, measured** (rework 2, a temporary trace, removed): from the first frame whose window shows
    any landed correction for the sim id to the admission's `tick=`. The far spawn at 100 and 144 Hz: 6 ticks in four
    of four runs. The co-op case at 144 Hz: the primary 6 ticks, the joiner 2, in both runs. The bound is 30. Rework 1's
    rule admitted the primary one tick earlier (5).
  - **The unguarded window** (design §5.5). Rule R guards only counted bodies, so a brawler is exposed from its
    registration until its admission: the client may insert a chunk within G of it, if another body or a target wants
    that chunk. Agreement lengthens that window by about one correction rotation over rework 1's rule (N/K ticks,
    `correctionRotationK` = 1). Every spawn path is still covered: a spawn point lies inside a teleport target, whose
    chunks within its radius (64 m ≥ G) are resident from the start set and held; a co-op joiner stands 1.5 m from a
    counted primary (og-brawler's `kJoinerRingRadius`), whose chunks within R_load are already in. The rest is §11's
    first known limit.
  - **The residual throw-back** (design R3). A restore at a shared minimum *below* a counted brawler's first fix returns
    its live state to the placeholder's lineage until its next landing, and the latch keeps it counted there. It needs an
    older correction of another brawler to arrive after this one's fix, so packets reordered in transit. It is not
    reproduced, and no admission rule prevents it; rework 1's rule shared it. Tasks 20 and 58 watch `[Terrain.Late]`.
  - **The interim source** (the lead's ruling, 2026-12-01 23:37, Plan A). The agreement is read from og-simulation's
    slot-provenance column, the one value `AuthorityAgreedKeptPrediction` and no other. That column is fenced:
    `SlotStateProvenance.h` FENCE 2 (`:53-71`, "no production reader", machine-checked by
    `TheProvenanceColumnCannotReachAnyProductionOutput`), and its note that a reader outside og-simulation sits outside
    that case (`:90-91`). The ruling allows this one reader until **task 11b**, which moves the read to task 75's
    production query (`newestAgreedLandingTick()` in the display snapshot) and removes every provenance name from this
    repository.
    - **Why it is safe meanwhile.** The value is the verdict itself: og-simulation writes it at one site, exactly when
      the landing's verdict is "correct" (`CorrectionCache.h:810-812`), beside the two bits task 75's query reads, and
      every later write keeps the three in step. So the interim equals task 75's query, and what is measured on it
      survives the swap. A wrong read only delays admission (a false negative) or is impossible (a false positive needs
      a "correct" stamp on a disagreeing landing). It enters no checksum and no wire.
    - **What bounds H3 meanwhile.** og-simulation reaches og-brawler-bevy only through a pin move, and the pin move to
      task 75's source is what triggers task 11b. A change to the column's write discipline cannot arrive here silently.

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
- **Configuration.** Its `build` shadows the base's and writes the peer's `StreamedStaticConfig` (K² slots, the bodies per
  slot, the one layer key) into the config before building.
- **The owner thread.** The doors are the owner thread's: a client's frame thread (FrameBounded), an authority's runner
  (FreeRunning). The C side posts each change to `StreamedChanges` (a mutex and a list). The world host drains the list
  into the doors only on its owner thread: in its `lockForStep` shadow, which the runner calls before each step, and when
  the C side calls the drain on a client's frame thread after each frame.
- **The queue bound.** og-tickdriver's queue holds 64 changes and a full one is an `OG_CHECK`. The world host counts the
  changes it queued and, in its `applyStreamedStatics_Step` shadow, the count queued before each apply; it never has more
  than 48 outstanding (a `static_assert` ties 48 below 64). A burst larger than that waits in `StreamedChanges` for the next
  step.
- **The member order.** The world host holds a pointer to the peer's `StreamedChanges`, so `ogb_peer` declares it before
  the host (a `static_assert`).

A forward in `SessionRuntime` would make this subclass unnecessary; it is a product change for the lead to schedule.

## 8. The log lines

| Line | When |
|---|---|
| `[Anchor] world=(x,y,z) role=authority\|client range=…` | once, at creation, on every peer, the floor's included (`range=none`, anchor 0) (§12) |
| `[Terrain.World] role=… cells=… spacing=… origin=x,z heights=min..max encoding=f32\|u16 K=… slots=… bodiesPerSlot=… targets=… startSet=… killPlane=…` | once, at creation; the origin and heights are world values, the kill plane is the sim frame's |
| `[StaticStream.Guard] …` | once, at creation: og-sim's guard line, every input and the radii |
| `[Terrain.Chunk] op=add\|remove coord=cx,cz slot=… hash=0x… tick=… nearest=…` | per change; `nearest` is the nearest counted body's distance to the chunk, −1 with none |
| `[Warning][Terrain.Late] coord=… slot=… tick=… nearest=…` | per onset of a late chunk |
| `[Warning][Terrain.SlotCollision] coord=… slot=… holder=cx,cz tick=…` | per onset of a refused chunk whose slot is held |
| `[Warning][Terrain.Offer] refused coord=… reason=hash offered=… recomputed=…` | per offer refused for its hash |
| `[Terrain.Body] simId=… counted tick=… x=… y=… z=… agreed=…` | when a body first enters the policy (§5), at its sim-frame position; `agreed` is the tick of the agreeing landing that admitted it on a client, `none` on the authority |
| `[Warning][Anchor.Range] simId=… distance=… limit=… tick=…` | per outward crossing of the anchor range by a counted body (§12) |
| `[Terrain.Horizon] lead=… inputDelay=… configuredLead=… configuredInputDelay=… tick=…` | a client, every 500 frames: the window's largest measures |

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

## 10. The tests

- `OgbWorldTest.cpp`: the content hash pinned to og-terrain's byte-layout value `0xabd8bb9f59bd2d33`, its holes, U16 and
  one-bit cases; the offer's refusals, a height above or below the manifest's bounds among them; every manifest field's
  refusal; the identity's fields, in and out; the start set,
  the start gating, `OGB_NOT_WANTED`, `OGB_HASH_MISMATCH` and its counter and line; the policy ticks and kill margin reaching
  the guard and world lines; the streamer loading ahead of a walk and evicting behind, a late chunk, the targets' hold and
  a slot collision.
- `OgbWorldSessionTest.cpp`, over UDP: a client drops 2 m onto the terrain at its spawn and rests 1.06 m above it on both
  peers, checked only after both `[Terrain.Body]` lines and 30 consecutive polls at rest on both peers (the presenter shows
  the client's placeholder now and then for about a second; a single poll was not enough, task 11's review F1); both load
  the same chunks with the same hashes; no late chunk, no collision, no refused change. A client at a spawn of (400, 400),
  beyond R_load plus a span from the origin, at paced 100 and 144 Hz frames, counts its brawler at the spawn with no late
  chunk (G-11). **Seen failing:** M-anyslot (any slot neither `Empty` nor `Predicted`) and M-landed (any slot whose
  `appliedCaptureRef` is `Ref` or `Sentinel`) each count it at the origin with four late chunks in four of four runs;
  rework 1's rule (G-10) passes it, as expected, since H2 needs two brawlers. The same far spawn at 144 Hz with a local
  co-op joiner, joined from the client's frame hook once its primary is counted, counts both within 2.5 m of the spawn
  with no late chunk (`OgbWorld.Session.AClientCountsTwoLocalBrawlersAtAFarSpawnAtHighFrameRates`); M-landed fails it on
  the primary. On the joiner alone it does not: the joiner does start at the origin placeholder, but in both runs its
  first frame showing a landed slot (4 ticks back) already held the replayed state at the ring, so that case pins
  multi-brawler admission end to end, not the joiner's placeholder. A client whose
  world differs in one identity bit is refused with `BuildMismatch`. The kill-plane margin's effect. A hidden
  `[ogbWorldSurvey]` case prints the heights.
- `OgbWorldSeamTest.cpp`, M-12: the brawler on a bare Jolt world with og-tickdriver's `StreamedStaticSlots`, four 32-cell
  chunks meeting at (0, 0) and two ahead. It stands on the corner for 60 ticks and walks 9 m along the shared edge x = 0.
  The control inserts all six before tick 1; five candidates insert the corner in reversed and shuffled orders and the two
  ahead at ticks 1, 100 and 300 (the brawler more than G from them). Every tick's synced state (og-sim's
  `writeCompositeToSyncedBuffer` over the brawler's state, the bytes its checksums use), Jolt's `liveStateHash` and the
  ground probe's hit (body, fraction) equal the control's on all 600 ticks. **Seen failing:** swapping the slots of (0, 0)
  and (−1, 0) moves the corner's ground hit from body 56 to 49 on all 600 ticks.

## 11. Known limits

- **The liveness gap: a brawler first seen where its client has no terrain is never counted** (the review of
  `impl/design_terrain_count/design.md`, change 1). It is a closed loop:
  - a client wants a chunk only within R_load of a counted body or within a target's radius (og-simulation's
    `StaticStreamPolicy.h`, the want rule; the targets are the config's spawn points);
  - a brawler with no ground under it in the client's world falls between landings, so every landing disagrees with the
    authority's state (the verdict compares the whole state; the position epsilon is an absolute 1e-4,
    og-simulation's `kDefaultSimilarityEpsilon`);
  - so it is never agreed, never counted (§5), and its ground is never wanted.
  - Rework 1's rule counted such a brawler after its first adoption and replay, so its ground loaded and the late chunk
    under it lasted only while it stood within G of it. Under agreement the gap has no bound.
  - **Who can hit it:** a late joiner or a reconnecting client that first sees a remote brawler more than the target
    radius (64 m) from every spawn point and more than R_load from every body it counts; and any brawler whose verdicts
    keep disagreeing for another reason: a field the comparator reads that the client never predicts, or range: beyond
    about 1 024 m one float32 step exceeds the 1e-4 epsilon, so agreement there needs bit-exact determinism.
  - **Who cannot:** the own brawler at a spawn point, whose ground is resident from the start set and held; a co-op
    joiner, placed 1.5 m from a counted primary; a respawn, which keeps its count through the `backedSince` latch.
  - **The fix is planned: task 76** (the roster carries each brawler's authority position, so a client starts it there,
    and the placeholder is gone at its source). It is a wire change, designed first.
  - **The interim limit** (the lead's ruling, 2026-12-01 23:37): a known limit only for runs that cannot hit it, gate 12
    and task 13. Tasks 57, 20, 58 and 24 depend on tasks 11b and 76; task 14 records admission delays at range.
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
  2^24 m every integer is exact in f32, which is what keeps a chunk-aligned offset exact.
- **The park height.** A manifest whose minimum height lies more than 500 m below the anchor's datum
  (`min_height − A.y < −500`) is refused with `OGB_WORLD_TOO_DEEP` (17). 500 m is the presenter's park snap,
  `Game::kParkSnap` (−0.5 · `kParkHeight`), read from the game type, so the check moves with it. A parked body (a pooled
  projectile) sits at the sim frame's (0, −1000, 0) (og-brawler's `brawlerProjectileSimulation::kParkHeight`), and the
  presenter snaps, rather than blends, a move longer than 500 m (og-sim's `RenderInterpolationParams::snapDistance`);
  parking and unparking draw no streak only while a live body stays more than 500 m from the park height, above −500 m
  in the sim frame. The check is on the minimum height as the criterion states, not on the kill plane `min − margin`:
  with the default 5 m margin a body can fall up to 5 m below −500 m before ring-out.
- **The anchor range.** `ogb_world_manifest::anchor_range_metres` (f32, byte 108, version 0's `reserved0`) is the limit;
  0, every version 0 caller's value, means the default 4000 m, which `ogb_world_manifest_init` writes. Non-finite or
  negative is `OGB_INVALID_ARGUMENT`. Task 14 sets it. It is not in the identity (§3).
  - **At start:** a config spawn point farther than the limit from A (3-D distance in the sim frame) refuses
    `ogb_peer_create_world` and `ogb_peer_config_world_identity` with `OGB_BEYOND_ANCHOR_RANGE` (18). og-brawler's
    `WorldConfig` refuses the same for og-terrain's manifest spawn points and match area (its centre's distance plus its
    radius), which the C manifest does not carry: in `from_manifest`, `identity`, `PeerConfig::identity` and
    `Peer::create` (`WorldConfig::reach_metres`).
  - **While running:** each frame, every counted body (§5) is measured; a body that crosses outward is counted in
    `ogb_counters::anchor_range_crossings` and logged once, `[Warning][Anchor.Range] simId=… distance=… limit=… tick=…`.
    It is not refused. A body that comes back inside and crosses again is logged again; a body that drops out of the
    counted set and reappears beyond the limit is a new crossing (`ogbWorld::AnchorRange`, a per-frame map like
    `backedSince`'s rebuild).
- `ogb_peer_anchor(peer, out[3])` returns A (0 for a floor peer).
- `[Anchor] world=(x,y,z) role=… range=…` is logged at creation on every peer, before the world lines.

**The conversions, and where each happens.**

| What | Direction | Where |
|---|---|---|
| a chunk's translation | world → sim | `ogbWorld::Lattice::chunkCorner`: the corner in double, then `WorldAnchor::toSim` (Y at the datum, so 0) |
| a chunk's heights | world → sim | `Lattice::simHeight`, per sample, in `heightFieldBatch` |
| the policy's grid (origin, height bounds) | world → sim | `Lattice::grid`, from `chunkCorner(0, 0)` and `simHeight`; so the policy's distances, G and the radii are measured in the sim frame, where its bodies are |
| the spawn points (game placements, the policy's targets) | world → sim | `simSpawnPoint`, in `gameConfigOf` and `streamerSetupOf` |
| the kill plane, default or override | world → sim | `simKillPlaneOf` |
| the seam check's reach | world → sim | `logWorldStart`, through `simHeight` |
| a pose's `world` | sim → world | `ogb_peer_poses`: `WorldAnchor::toWorld(local)`, f64 |
| the anchor-distance checks | in the sim frame | `validateWorldRange` (start), `AnchorRange::frame` (running) |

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
  `TheAnchorRangeCountsEachOutwardCrossingOnce`.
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

