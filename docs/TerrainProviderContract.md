<!-- SPDX-License-Identifier: MPL-2.0 -->
# The terrain-provider contract (og-terrain)

This document is the contract between og and any world that supplies terrain, and the rationale of the crate that
implements it: `crates/og-terrain` (every file under `crates/og-terrain/src/` and `crates/og-terrain/tests/` points
here). It is MPL-2.0, like the crate. The per-engine checklist for writing an adapter is `docs/WorldPorting.md`.

Version 1 of the contract. Where this document and the crate disagree, the crate's tests decide, and this document is
wrong.

<!-- lint-external-ref: HeightFieldShape.cpp -- Jolt's file, under extern/og-simulation-jolt/ThirdParty, which the lint does not index -->
<!-- lint-external-ref: HeightFieldShape::ProjectOntoSurface -- a Jolt function in HeightFieldShape.cpp, under ThirdParty -->
<!-- lint-external-ref: ProjectOntoSurface -- a Jolt function in HeightFieldShape.cpp, under ThirdParty -->
<!-- lint-external-ref: GetSupportingFace -- a Jolt function in HeightFieldShape.cpp, under ThirdParty -->
<!-- lint-external-ref: heightmapResolution -- Unity's terrain API, outside this tree -->
<!-- lint-external-ref: mul_add -- Rust's standard f64 method; the sentence says the crate never calls it -->

## 1. What the crate is

- **Engine-free and dependency-free.** `crates/og-terrain/Cargo.toml` has no `[dependencies]`, no
  `[dev-dependencies]` and no `[build-dependencies]`, so `cargo tree -p og-terrain` (and `-e all`) prints the crate
  alone. It depends on no other crate of this repository, so no BUSL code reaches it.
- `#![forbid(unsafe_code)]` holds for the whole crate.
- It holds the data types of the contract (the layout, chunk coordinates, sample rectangles, height encodings, holes,
  the triangulation diagonal, chunks and host tiles, the content hash, the world manifest and its identity), the
  `TerrainProvider` trait, and three stand-in providers: `FlatTerrain`, `TiledTerrain` and `SeededTerrain`.
- It also holds `SampledTerrain`, a provider over a host's point-sampled height function, and a conformance helper that
  any provider's tests can run (§13).
- What it does not hold: the Jolt heightfield shape and its quantisation range (task 8), static batches and rule R
  (task 27), the anchored frame (task 13), the C ABI's recomputation of the hash and the `[Terrain.Chunk]` log line
  (task 11, `docs/OgbWorld-rationale.md`).

## 2. The layout

A world has one `TerrainLayout`, fixed for its lifetime (`crates/og-terrain/src/layout.rs`).

| Field | Meaning | Stand-in |
|---|---|---|
| `cells_per_chunk` (N) | cells per chunk side; a chunk has (N+1)² samples | 64 |
| `spacing` (s) | metres between samples | 1.0 |
| `origin_x`, `origin_z` | world position of lattice sample (0, 0), f64 metres | 0, 0 |
| `min_height`, `max_height` | the world's height bounds, metres (they set the kill plane, the static bounds and Jolt's quantisation range) | per provider |
| `encoding` | how a chunk's samples are stored (§4) | F32 |
| `production` | `Seeded { seed }` (a pure function of seed and coordinate) or `Data` (every peer reads the same files) | `Seeded` |

`TerrainLayout::validate` refuses N = 0 or N > 4096, a non-finite or non-positive spacing, a non-finite origin, bounds
that are not finite or have min > max, and a U16 encoding with a non-positive or non-finite scale or offset.

**The lattice (D11).** og owns the chunking. The world is one lattice of samples: sample (I, J), with `i64` indices, sits
at x = `origin_x` + I·s, z = `origin_z` + J·s (`TerrainLayout::sample_x`, `sample_z`, computed in f64). Chunk
(cx, cz), with `i32` indices, is the sample rectangle with I ∈ [cx·N, cx·N + N] and J ∈ [cz·N, cz·N + N]. With the
stand-ins' origin of 0 that is design §6's x ∈ [cx·N·s, (cx+1)·N·s], z ∈ [cz·N·s, (cz+1)·N·s].

**Coordinates.** The world's XZ plane, Y up, right-handed, metres: og-sim's frame, which
`extern/og-simulation/OGSimulation/SimulationFrame.h` fixes by `static_assert` (+Y up, −Z forward, +X right, the
metre).

**Sample order.** Row-major, x fastest: sample (i, j) of a chunk, local indices 0..=N, is index j·(N+1) + i
(`Chunk::index`). It is lattice sample (cx·N + i, cz·N + j).

**Shared edges.** Neighbours share their edge samples: sample (N, j) of chunk (cx, cz) is lattice sample
((cx+1)·N, cz·N + j), which is sample (0, j) of chunk (cx+1, cz), and likewise in z. A provider that produces each
sample as a function of its lattice index gets this bit for bit by construction; the stand-ins do (§10).

## 3. Requests: og asks for chunk rectangles

- `SampleRect { i0, j0, cols, rows }` is a rectangle of lattice samples. `TerrainLayout::chunk_rect` gives chunk
  (cx, cz)'s rectangle, (cx·N, cz·N, N+1, N+1); `TerrainLayout::chunk_of_rect` is its inverse and returns `None` for any
  other rectangle.
- `TerrainProvider::request(rect)` accepts only a chunk's rectangle. Anything else is refused with
  `RequestError::NotAChunkRect`. Requests are asynchronous: a chunk is ready when `poll()` returns it. The stand-ins
  answer in request order, one chunk per `poll`.
- **Re-cutting a host's own tiles.** A host whose tiles are not og chunks (Unity's 2ⁿ+1 tiles, Unreal's landscape
  components, Terrain3D's regions) holds each tile as a `Tile { rect, samples, holes }` placed on og's lattice, and
  `Chunk::cut_from(layout, coord, tile)` copies the chunk's rectangle out of it (`Tile::cut`). The cut copies samples
  and holes and keeps the encoding: no resampling, no arithmetic. It requires the host's lattice to coincide with og's
  (same spacing, sample positions on og's lattice); a rectangle not inside the tile is refused with
  `ChunkError::RectOutside`. A chunk that spans two host tiles needs the tiles joined first; the crate has no join
  today.
- Example (the test `a_257_sample_source_recut_into_og_chunks_is_bit_identical_to_its_rows`): a 257 × 257 tile (Unity's
  `heightmapResolution` 257, which no Jolt block size divides: research R1 §1c) is 256 cells, so four og chunks of 65
  samples per axis, 16 chunks in all. Every row of every chunk is bit-identical to the source's row.

## 4. Height encodings

`HeightEncoding` is `F32` or `U16 { scale, offset }`; a chunk's `HeightSamples` hold either `F32(Vec<f32>)` or
`U16 { scale, offset, raw }`.

- **The decode is fixed:** height = (offset + scale · u), computed in f64 and rounded once to f32 (`decode_u16`; Rust's
  f64-to-f32 cast rounds to nearest). It is a pure function of (u, scale, offset) in one binary, so every peer decodes
  alike (R1 F2). `Chunk::to_f32` and `HeightSamples::to_f32` apply it to every sample.
- Heights are world Y in metres. The anchor (design §8) is subtracted later, at the C ABI, not here.
- A U16 chunk and its F32 conversion hash differently before the conversion and identically after it (§7, and the
  test `u16_tile_hashes_equal_its_f32_conversion_only_after_conversion`). A peer that receives U16 and one that
  receives the converted F32 therefore agree only after both have converted. The C ABI (task 11) hashes the form it
  is offered and inserts its f32 conversion; the world identity holds the encoding, so peers that agree on the world
  offer the same form (`docs/OgbWorld-rationale.md` §3, §4).
- Unreal's landscape is the case U16 exists for: R1 §4 gives scale = (actor Z scale / 128) cm, to be converted to
  metres. Task 32 checks it.

## 5. Holes

- Holes are per sample, with Jolt's semantics. `Chunk::holes` and `Tile::holes` are either empty (no holes) or one
  `bool` per sample, `true` = no collision.
- **The footprint, verified in Jolt 5.6.0** (`HeightFieldShape::ProjectOntoSurface`, `GetSupportingFace` and the
  triangle walk in `HeightFieldShape.cpp`): a triangle exists only when all three of its samples have collision. So a
  hole sample removes every triangle that uses it: both triangles of the quads whose diagonal ends at it, and one
  triangle of each of the two other quads that touch it. `Chunk::surface_height` returns `None` exactly there; the test
  `one_hole_changes_the_hash_and_removes_exactly_its_triangles` walks all eight triangles around one hole.
- Jolt marks a hole with the height value FLT_MAX (its no-collision value). The crate keeps a separate mask instead, so
  a hole sample still has a height and both encodings can carry holes. Task 8 maps the mask onto Jolt's value.
- A per-quad hole (Unreal, Unity, PhysX) cannot be written exactly as per-sample holes. Such a tile goes through the
  `StaticTriangleMesh` fallback (`extern/og-simulation/OGSimulation/StaticGeometry.h`), R1 F4.
- The stand-ins emit no holes. An all-`false` mask hashes like an empty one (§7).

## 6. The triangulation diagonal, in og's frame

`TRIANGULATION_DIAGONAL` is `Diagonal::I0J0ToI1J1`: quad (i, j) is split along the diagonal from sample (i, j) to
sample (i+1, j+1), that is from its low-x, low-z corner to its high-x, high-z corner.

- The two triangles are (i, j), (i, j+1), (i+1, j+1), used where the fraction along z ≥ the fraction along x, and
  (i, j), (i+1, j+1), (i+1, j) elsewhere. `Chunk::surface_height` and `TerrainProvider::height_at` interpolate on them
  with Jolt's formulas.
- **Why this one:** it is Jolt's. In `HeightFieldShape.cpp`, `GetPosition(x, y)` places sample (x, y) at
  offset + scale · (x, height, y), so Jolt's x is og's +X and Jolt's y is og's +Z, and the sample index is
  x + y · sampleCount, og's j·(N+1) + i. `ProjectOntoSurface` and `GetSupportingFace` split each quad along
  (x, y)–(x+1, y+1) and pick the first triangle when the y fraction ≥ the x fraction. This holds when task 8 builds the
  shape with an identity rotation and og's sample order.
- `Diagonal::I1J0ToI0J1` names the other split, so an adapter can state a host's convention and compare it. A host with
  per-quad diagonal flips (Unreal's edge-turned quads, PhysX's tessellation flag, parry's zigzag) maps exactly only
  through the triangle-mesh fallback for those tiles (R1 F3).
- A host frame of the other handedness (Unity, Unreal) reflects the lattice: its rows reverse, and with them the
  diagonal. The adapter must state the diagonal after its axis map (W1).
- The test `the_surface_follows_the_contract_diagonal` pins the heights on both triangles of one quad; the opposite
  split fails it.

## 7. The content hash

FNV-1a 64 (`crates/og-terrain/src/fnv.rs`: offset basis 0xcbf29ce484222325, prime 0x100000001b3, checked against the
published vectors for "", "a" and "foobar") over this byte stream. Every multi-byte field is little-endian, and every
float enters as its IEEE bit pattern.

| # | Field | Bytes | F32 chunk | U16 chunk |
|---|---|---|---|---|
| 1 | magic | 4 | `OGTC` | `OGTU` |
| 2 | version (`CONTENT_HASH_VERSION`) | 4 | u32 1 | u32 1 |
| 3 | N | 4 | u32 | u32 |
| 4 | s | 4 | the f32's bits | the f32's bits |
| 5 | cx | 4 | i32 | i32 |
| 6 | cz | 4 | i32 | i32 |
| 7 | scale, offset | 16 | absent | each f64's bits |
| 8 | samples | 4 or 2 per sample | each f32's bits, sample order (§2) | each u16, sample order |
| 9 | holes | 4 + 1 per sample | only if any sample is a hole: `HOLE`, then one byte per sample, 1 = hole | same |

- **Rows 1–6 and 8 of an F32 chunk are design §6's layout exactly:** the magic `OGTC`, a version, N, the bits of s,
  cx, cz, then the samples' little-endian bits. The test `content_hash_follows_the_design_byte_layout` writes that byte
  stream out by hand for a 2 × 2 chunk and compares, and it pins the result.
- Rows 7 and 9 are R1's additions. The U16 form takes its own magic, so the two encodings can never collide by layout.
  A chunk without holes has no row 9, so its hash is exactly design §6's. The stream is unambiguous: N fixes the sample
  count, so whatever follows the samples is either nothing or the hole section.
- `Chunk::content_hash` hashes the fields as they are. `Chunk::validate` checks the counts (samples = (N+1)², the hole
  mask empty or (N+1)²) and N ≥ 1.
- The provider computes the hash when it produces a chunk. The C ABI recomputes it and refuses a mismatch with
  `OGB_HASH_MISMATCH` (task 11). Every peer logs `[Terrain.Chunk] op=… coord=… slot=… hash=… tick=… nearest=…`, and
  the scenario check and the gates compare those lines (`docs/OgbWorld-rationale.md` §8).

## 8. The world manifest and its identity

`WorldManifest` (`crates/og-terrain/src/manifest.rs`) holds what every peer must agree on (D12), so that a peer with a
different world is refused at og-net's handshake (`BuildMismatch`), with no wire change.

| Field | What |
|---|---|
| `anchor` | f64 world metres, og axes (design §8); integer, X and Z chunk-aligned |
| `layout` | the whole `TerrainLayout` (§2): lattice, N, s, height bounds, encoding, production and seed |
| `generator_version` | the provider's generator version (review N-6) |
| `generator_params_hash` | the provider's hash of its generator parameters |
| `golden_chunk_hash` | the content hash of chunk (0, 0), computed at start (N-6) |
| `slots` | `SlotScheme { grid_k, bodies_per_slot }`: the toroidal slot grid K (design §7, 8) and the bodies per slot (R1 F10, 1). og-brawler-bevy adds a reserved slot per cell a spawn point can hold, K² + R in all (task 77b, `docs/OgbWorld-rationale.md` §5) |
| `match_area` | optional `MatchArea { centre, radius }` |
| `spawn_points` | the teleport targets every peer must have loaded (review M-3) |
| `baked_package_hashes` | the hashes of baked world packages (task 38) |
| `game_data_hash` | a hash the game computes over its own world rules (the brawler's kill volumes and leave rule, task 28); 0 = none |

- **Why both a version, a parameter hash and a golden chunk.** The version catches a deliberate generator change, the
  golden chunk an accidental one. Neither catches every parameter: `TiledTerrain`'s periods 2 and 3 give the same chunk
  (0, 0) (the test `stand_in_generators_are_identified` shows it), so the parameters are hashed too.
- **`WorldManifest::new(provider, anchor, golden)`** takes the layout, the version and the parameter hash from the
  provider, and the standard slot scheme (K = 8, one body per slot). The host computes the golden hash at start by
  requesting chunk (0, 0); the stand-ins can also give it synchronously, through `chunk(ChunkCoord::ORIGIN)`.
- **`WorldManifest::validate`** refuses an invalid layout (`ManifestError::Layout`), an anchor that is not finite and
  integer (`AnchorNotInteger`), and an anchor whose X or Z is not on the chunk grid measured from the lattice origin
  (`AnchorNotChunkAligned`). The identity does not require a valid manifest.
- **The byte layout (`WorldManifest::bytes`).** Little-endian, floats as bits, each written as `value + 0.0`, so a −0.0
  hashes as +0.0 (the C ABI's world identity does the same): the magic `OGWM`; u32 version 1; the
  anchor (3 × f64); `origin_x`, `origin_z` (f64); N (u32); s, `min_height`, `max_height` (f32); the encoding, a u8 tag
  (0 = F32; 1 = U16 followed by scale and offset as f64); the production, a u8 tag (0 = Seeded followed by the seed as
  u64; 1 = Data); `generator_version` (u32); `generator_params_hash` and `golden_chunk_hash` (u64); `grid_k` and
  `bodies_per_slot` (u32); the match area, a u8 tag (0 = none; 1 = the centre as 3 × f64 and the radius as f64); the
  spawn point count (u32), then 3 × f64 each; the baked hash count (u32), then a u64 each; `game_data_hash` (u64). The
  stand-in manifest is 119 bytes.
- **The widening rule, 64 to 32 bytes.** `WorldManifest::identity` returns four lanes of 8 bytes
  (`WORLD_IDENTITY_LANES`): bytes 8k..8k+8 are the little-endian FNV-1a 64 of the byte k followed by the manifest
  bytes, for k = 0, 1, 2, 3. The prefix makes the lanes differ. FNV-1a is not a cryptographic hash: the identity guards
  against mistakes, not against a peer that lies. The C side folds it into og-net's 32-byte `buildIdentity` as the
  world manifest's provider identity (`docs/OgbWorld-rationale.md` §3).
- The tests show the identity changing when the anchor's X moves by one chunk (64 m), with the seed, the generator
  version, the parameter hash, the golden hash, a height bound, K, a spawn point, the match area, a baked hash and the
  game hash, and they pin one identity. `manifest.rs`' own test shows a −0.0 anchor, origin, match-area centre, spawn
  point, `min_height` and `max_height` giving the +0.0 manifest's bytes and identity.

## 9. The provider trait

```
pub trait TerrainProvider {
    fn layout(&self) -> &TerrainLayout;
    fn generator_version(&self) -> u32;
    fn generator_params_hash(&self) -> u64;
    fn request(&mut self, rect: SampleRect) -> Result<(), RequestError>;
    fn poll(&mut self) -> Option<Chunk>;
    fn height_at(&self, x: f64, z: f64) -> Option<f32>;
}
```

- `height_at` is for spawn placement. It returns the height of the triangulated f32 surface (§6) at world (x, z), or
  `None` where the provider has no data or the point is on a hole. It is the provider's surface, before Jolt's 16-bit
  quantisation, so it can sit up to Jolt's quantisation step away from the collision surface. R1 recommends snapping a
  spawn to the ground with a simulation sweep instead; `height_at` gives the sweep its start.
- At a lattice sample, `height_at` returns that sample's height bit for bit; between samples it equals
  `Chunk::surface_height` of the chunk that holds the point (the test `height_at_is_the_triangulated_surface_of_the_chunks`).
- The stand-ins and `SampledTerrain` are `Send`, so a host can generate on a worker thread.

## 10. The stand-ins

All three use the stand-in layout (N = 64, s = 1.0, origin 0, F32), or another grid through `with_grid`. Each has a
synchronous `chunk(coord)`, a pure function of its parameters and the coordinate, and a generator version of 1.
`lattice_height(i, j)` returns one lattice sample's height, so a test can wrap a stand-in as a point-sampled height
function (§13). Each sample is a function of its lattice index only, so neighbours' shared edges are computed from the
same inputs and are bit-identical (§2).

- **`FlatTerrain`**: every sample is one height; the height bounds are that height. Its production is
  `Seeded { seed: 0 }`.
- **`SeededTerrain`**: value-noise fBm, four octaves, lattice cells of 128, 64, 32 and 16 samples.
- **`TiledTerrain`**: the same construction with cells of 64, 32, 16 and 8 samples, wrapped with a period of P chunks:
  chunk (cx, cz) equals chunk (cx mod P, cz mod P), the mathematical mod. The noise's node indices wrap modulo P·N / c,
  so P·N must be divisible by every cell c; `TiledTerrain::with_grid` refuses any other period
  (`StandInError::Period`), and P = 0. With N = 64 every P ≥ 1 works.

**The noise, and why it is the same on every machine.** Each octave hashes (seed, octave, node i, node j) with the
splitmix64 finaliser (integer arithmetic only), keeps 53 bits as a value in [0, 1), and blends the four corner values of
its cell bilinearly, each axis weighted by the quintic fade 6t⁵ − 15t⁴ + 10t³, where t is the sample's offset in its
cell divided by the cell size. Octave k adds A_k · (v − 0.5) with A_k = a · c_k · s and a = 0.05. Everything is
f64 addition, subtraction, multiplication and division, with integer floor division and remainder; there is no
transcendental function and no `mul_add`, and Rust never fuses a multiply and an add on its own. The sum is rounded to
f32 once. So the result depends only on IEEE 754 basic operations, which give the same bits on every conforming
machine and thread. The tests compare a 5 × 5 block's hashes from two instances and from a second thread, and pin
chunk (0, 0)'s hash for seed 1.

**Relief, bounded and reported.** v ∈ [0, 1), so |h| ≤ ½ · Σ A_k: 6 m for `SeededTerrain` (a·s·240/2), 3 m for
`TiledTerrain` (a·s·120/2), at s = 1. The layout's height bounds are ∓ that bound, rounded to f32 and moved one f32
step outward. `relief_bound()` reports it. Over the test's 5 × 5 block the samples spanned [−3.18, 2.44] m (seeded,
seed 1) and [−1.86, 2.15] m (tiled, seed 7, P = 3).

**Slopes ≤ 30°, by construction.**
- Along x (z fixed), an octave's height is A_k times a fade-weighted blend. The fade's derivative is at most 15/8 at
  t = ½, t advances by 1/c_k per sample, and two corner values differ by less than 1. So the octave's slope along x is
  at most A_k · (15/8) / (c_k · s) = (15/8) · a. The same holds along z. Four octaves give at most 4 · (15/8) · a = 0.375
  per axis.
- The fade's derivative is 0 at t = 0 and t = 1, so the surface is continuously differentiable across cell borders, and
  the mean value theorem applies to every step between neighbouring samples.
- A triangle's gradient (§6) has one component that is a difference between two samples of the same row and one that is
  a difference between two samples of the same column. Each is bounded by the per-axis bound, so the gradient's
  magnitude is at most √2 · 0.375 = 0.530, that is 27.9°, below tan 30° = 0.577.
- The bound is a compile-time check in `crates/og-terrain/src/standin.rs`: tan² of the bound must be below 1/3, for both
  octave sets, or the crate does not compile. It is seen failing with a = 0.06 (bound 32.5°).
- The rounding to f32 moves a sample by at most half an f32 step: at |h| < 8 m, 2⁻²² m. Over one 1 m step that tilts a
  triangle by under 10⁻⁶, far inside the 0.047 margin between the bound and tan 30°. At a spacing of 1 cm it is still
  under 10⁻⁴.
- Measured over the test's 5 × 5 block: 8.74° (seeded, seed 1) and 10.96° (tiled, seed 7, P = 3). The bound is a worst
  case that needs every octave at its steepest in the same place.

## 11. The tests

`crates/og-terrain/tests/contract.rs` checks the contract types; `crates/og-terrain/tests/standins.rs` checks the
stand-ins; `crates/og-terrain/tests/sampled.rs` checks `SampledTerrain` and the conformance helper (§13). Each test that
guards an acceptance criterion has been seen failing against a poisoned copy of the crate; the poisons and their results
are in the tasks' impl notes (tasks 7 and 23a).

## 12. Assumptions about a host's world: checks to run against its code

Each assumption is phrased as a check. Task 22 runs them against a host game, and every engine adapter runs them
against its host. "If false" says what changes.

| # | Check against the host's code | If false |
|---|---|---|
| A1 | Its terrain stores one height per XZ sample on a regular grid (find the height array) | Overhangs, caves and voxels become triangle-mesh batches (`StaticTriangleMesh`); streaming stands |
| A2 | Every og chunk rectangle can be produced from its tiles by copying: same spacing, samples on og's lattice (§3) | The adapter resamples, and must stay bit-exact on every peer |
| A3 | Neighbouring tiles share their edge samples (compare a tile's last row with the next tile's first) | The adapter takes the shared row from one tile, so both chunks read the same bytes |
| A4 | Heights are metres in world Y, Y up, right-handed, or there is one fixed axis and unit map (W1) | A fixed signed permutation and scale in the adapter |
| A5 | The heights read are its full-resolution source data, never its collision or a LOD | Physics reads the finest level; LOD is render-only |
| A6 | A chunk's heights are a pure function of seed and coordinate, or of files every peer has | Authority-announced streaming with server-sent heights (task 25) |
| A7 | Its generator gives bit-identical f32 results on every machine (same binary, x86-64): no fast-math, no FMA that depends on the CPU, no thread-count-dependent sums, no uninitialised reads | Hash mismatches; fall back to task 25 |
| A8 | Nothing changes the terrain at runtime (no digging, no deformation) | Versioned chunks and announced edits (task 25) |
| A9 | Its slopes stay mostly under the brawler's 45° walkable limit; steeper ground is meant to be unwalkable | Gameplay tuning, not architecture |
| A10 | Its holes, if any, are per sample (§5) | Per-quad holes: that tile becomes a triangle mesh |
| A11 | Producing a chunk takes well under the time a brawler needs to cross the guard distance G (design §7) | A larger load radius, or prefetch along the velocity |
| A12 | One match's fights stay in an area spanning fewer than K = 8 chunks per axis. A spawn point's own cells no longer count: they take reserved slots (task 77b), so a body far from a spawn point never meets its toroidal partners; bodies, and a client's transient start targets, still share the K × K grid | More slots, or authority-assigned slots (task 25, task 40) |
| A13 | ~~A match area stays within ±4 km of where it began~~ **False (user, 2026-11-28): players roam the whole world** | Design §8.1: task 14 measures how far f32 stays good enough; task 40 chooses |
| A14 | It renders at tens of km with its own floating origin, and accepts world positions as f64 | og supplies a render origin (the anchor) |
| A15 | Its physics objects, if any, need no collision with the brawlers; brawlers collide with terrain only | Bridge its statics into og's (static only), or a real interaction design |
| A16 | It can run og's server as a second process, or connect to a dedicated one | An in-process authority on its own thread |
| A17 | Its Bevy version is 0.20 or close | Port `bevy_og_brawler` |
| A18 | It builds on Windows x86-64 with MSVC | The C++ stack builds with clang elsewhere, but cargo with CMake is untested there |
| A19 | Its triangulation diagonal, after the axis map, is og's (§6), or the affected tiles can become triangle meshes | Render and physics disagree on flipped quads; count them or use the fallback |
| A20 | It can produce data for a place its own streaming has not loaded (on the server too) | Rule R cannot load around remote brawlers; a baked package (A23) |
| A21 | Nothing edits the world inside a running match area | Refuse edits while the area is locked, or toggleable statics |
| A22 | Its dynamic objects use one of W9's four options | They cannot take part in rollback |
| A23 | Its world can be produced without the host engine (a baked package), if a headless authority is wanted | The authority needs the host engine |
| A24 | Its world is centred near (0, 0, 0), and its half-diagonal is at most R_ok (task 14) | Zones, a moving anchor or double precision (task 40) |
| A25 | Its players stay in one cluster, rarely more than 100 m apart | One shared origin cannot follow them all (task 40) |
| A26 | A session has at most 8 brawlers (`kMaxSimulatableSlots`, `extern/og-simulation/OGSimulation/BodySlotOccupancy.h`; the user confirmed on 2026-11-28 that no world needs more) | Raise the slot count in og-sim, and every table sized by it |

## 13. Point-sampled hosts

Many worlds have no stored tiles: their terrain is a pure height function h(x, z) of a seed, evaluated wherever a
height is needed (value or gradient noise, fBm and the like). Such a host does not need §3's re-cut. `SampledTerrain`
(`crates/og-terrain/src/sampled.rs`) is a `TerrainProvider` over that function, and the conformance helper
(`crates/og-terrain/src/conformance.rs`) checks any provider against this contract. Neither names or knows a host.

### Construction

`SampledTerrain::new(layout, generator_version, generator_params_hash, evaluation, height)`:

- `layout` is the host's `TerrainLayout` (§2). It must pass `TerrainLayout::validate` (else `SampledError::Layout`) and
  use the F32 encoding, because the function returns f32 metres (else `SampledError::Encoding`). Its height bounds are
  the host's claim; the conformance helper checks every sample against them.
- `generator_version` and `generator_params_hash` are passed through to the trait, and so into the manifest (§8). The
  host chooses them: the version changes with its generator's code, and the parameter hash covers every parameter that
  changes the output, such as the seed, the octaves and the scales.
- `height` is any `Fn(f64, f64) -> f32` that is `Send + Sync + 'static` (`HeightFn`). It is called with a lattice
  sample's world x and z in metres and returns world Y in metres.
- `evaluation` is `Evaluation::OnPoll` or `Evaluation::WorkerThread`.
  - `OnPoll` evaluates a chunk inside `poll`, on the caller's thread.
  - `WorkerThread` starts one thread, named `og-terrain-sampled` (`SAMPLED_WORKER_THREAD_NAME`), which evaluates the
    requested chunks one after another. A failed spawn returns `SampledError::WorkerSpawn`.

### What it guarantees

- **Requests (§3).** Only a chunk's rectangle is accepted; any other returns `RequestError::NotAChunkRect`, and nothing
  is queued.
- **Order.** `poll` returns chunks in request order with either evaluation.
  - `OnPoll` uses the stand-ins' FIFO.
  - The worker is a single thread that reads one request channel and answers on one chunk channel, so it finishes
    chunks in request order. With the worker, `poll` returns `None` until the next chunk is ready, because requests are
    asynchronous (§3).
  - It is one thread, not a pool, because a pool returns chunks in completion order. The test
    `poll_keeps_request_order_with_the_worker_thread_off_and_on` makes the first chunk slow, and a pool of two
    threads fails it.
- **Positions in f64.** Sample (I, J) is evaluated at exactly `TerrainLayout::sample_x`(I) and `sample_z`(J), that is
  origin + I·s computed in f64 (§2). An f32 computation would hand the function other positions:
  - with the stand-ins' s = 1 and origin 0, an f32 sum is exact only up to 2²⁴ samples (16 777 km);
  - with a spacing such as 0.1 m it already differs at I = 3, and with an origin that is not an f32 (1000.1 m, say) at
    I = 0.
  - The test `a_closure_reproducing_seeded_terrain_gives_its_chunk_hashes_bit_for_bit` evaluates a block of chunks
    near 300 000 · 64 samples, beyond 2²⁴. Summing x in f32 there changes the first chunk's hash, while the block at
    the origin still matches.
- **Shared edges (§2).** Every sample is evaluated from its lattice index alone, so two neighbours evaluate their shared
  edge at the same (x, z). The edge is bit-identical whenever the function is deterministic.
- **`height_at` (§9).** It evaluates the four corners of the quad that holds (x, z) and interpolates them with
  `Chunk::surface_height` on a one-cell chunk. So it equals the surface of the chunk that holds the point, without
  generating that chunk.
- **Synchronous access.** `chunk(coord)` and `lattice_height(i, j)` evaluate on the caller's thread, as the stand-ins'
  `chunk` and `lattice_height` do.
- **Panics.** A panic in the function on the worker thread is raised again, with its payload, by the next `poll` that
  finds the worker gone. With `OnPoll` it panics inside `poll` directly.
- **Drop.** Dropping the provider closes both channels and joins the worker. The worker finishes the chunk in progress
  and drops the rest of its queue; it never drains the queue (the test
  `dropping_the_provider_stops_the_worker_after_the_chunk_in_progress`).
- **No holes.** Its chunks are F32 with no hole mask. A host with holes is not purely point-sampled; it needs its own
  provider, or the triangle-mesh fallback (§5).

What it cannot guarantee is the function itself. A6 and A7 (§12) remain checks against the host's code: the function
must be pure in (seed, x, z) and give the same f32 bits on every machine. The conformance helper tests this inside one
process, across instances and threads; a pinned golden chunk extends the test across builds and machines.

### The conformance helper

`check_conformance(make, &spec)` returns a `ConformanceReport`, or a `ConformanceError` when the provider breaks the
request protocol. It adds no dependency; it is in the crate, not in a test module, so a host's adapter can call it from
its own tests.

- `make` builds a fresh provider. It is called three times: twice on the calling thread, and once on a scoped second
  thread, so the provider need not be `Send`.
- `ConformanceSpec` holds:
  - the `ChunkBlock` to fetch (`ChunkBlock::around(centre, radius)` or `ChunkBlock::new(min, side)`);
  - an optional `GoldenChunk { coord, hash }`;
  - optional limits on the maximum slope (degrees) and on the diagonal difference (metres);
  - a timeout. `ConformanceSpec::new(block)` sets no golden chunk, no limits and `DEFAULT_CONFORMANCE_TIMEOUT`
    (120 s).
- **Fetching.** `fetch_block` and `fetch_chunks` request each chunk's rectangle, then poll, yielding the thread, until
  every chunk has arrived. They fail with a `ConformanceError` when:
  - a request is refused;
  - the timeout passes;
  - a chunk arrives out of request order;
  - `Chunk::validate` refuses a chunk;
  - a chunk's N or s differs from the layout.

**The checks.** Each failed check adds a `ConformanceFailure` to the report; `passed()` is true when there is none.

| Check | Fails when |
|---|---|
| Shared edges | for every east and every north neighbour pair in the block, a sample of the shared edge differs in its f32 bits (`to_bits`) or its hole flag. One failure per sample; a one-ulp nudge fails |
| Two instances | the second instance's content hashes of the block differ from the first's; the report names the first chunk that differs |
| Two threads | the instance built on the second thread differs in the same way |
| Golden chunk | the first instance's content hash of `golden.coord` is not `golden.hash` |
| Bounds | a sample is not finite or lies outside the layout's [`min_height`, `max_height`] |
| Slope limit (optional) | the largest slope in the block exceeds the limit |
| Diagonal limit (optional) | the largest diagonal difference exceeds the limit |

**The measurements**, which the report always carries:
- **The slope histogram** (`slope_histogram`). It covers every triangle of og's split (§6), except triangles with a hole
  sample (Jolt's footprint, §5).
  - A triangle's slope is the arctangent of its gradient's magnitude, in degrees.
  - There are 18 bins of 5° (`SLOPE_BINS`, `SLOPE_BIN_DEGREES`), the last one including 90°, plus the maximum.
  - The arctangent is used only for this measurement and is never hashed.
- **The diagonal difference** (`diagonal_difference`). For each quad without a hole corner, it is
  |(h00 + h11) − (h10 + h01)| / 2, and the report keeps the largest value and its quad.
  - This is the largest vertical gap between og's triangulation (§6) and the other diagonal's.
  - Both surfaces are linear on each of the four triangles that the two diagonals cut, and they agree at the corners.
    So the gap is 0 at the corners and largest at the quad's centre, where og's surface is (h00 + h11) / 2 and the
    other one (h10 + h01) / 2.
  - A host that renders with the other diagonal (A19) draws its ground up to this far from the collision surface.
  - The difference is 0 for any plane.

Measured over the 5 × 5 block around chunk (0, 0), with a 30° slope limit (the test
`the_conformance_helper_passes_on_the_stand_ins`):

| Provider | Passed | Max slope | Triangles per 5° bin, from 0° | Max diagonal difference |
|---|---|---|---|---|
| `FlatTerrain` (2.5 m) | yes | 0° | 204 800 | 0 m |
| `TiledTerrain` (seed 7, P = 3) | yes | 10.955° | 170 723, 33 965, 112 | 0.0188 m |
| `SeededTerrain` (seed 1), golden chunk pinned | yes | 8.740° | 188 699, 16 101 | 0.0099 m |
| `SampledTerrain` over `SeededTerrain`'s function, both evaluations | yes | the same as `SeededTerrain`, hash for hash | | |

The test `the_conformance_helper_fails_on_a_one_ulp_edge_nudge` raises one shared-edge sample of chunk (1, 0) by one
ulp; the report holds exactly that one failure. The test `the_conformance_helper_reports_each_kind_of_failure` makes
each of the other checks fail once.
