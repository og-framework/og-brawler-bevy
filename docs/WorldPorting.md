<!-- SPDX-License-Identifier: MPL-2.0 -->
# Porting og to another engine's world: the adapter checklist

An adapter connects one engine's world (its terrain, its static geometry, its levels) to og. This is the list of its jobs,
W1–W10, each with the checks to run against the host's code. The contract the adapter fills is
`docs/TerrainProviderContract.md`; the assumption numbers (A1–A26) are that document's §12.

Sources: design §14.1 and research R1 §3c, §4. Engine facts marked "R1" come from that research and have not been
re-verified here; each one is a check for the engine's own adapter task, not a promise.

<!-- lint-external-ref: Marker3D -- Godot's node type, outside this tree -->

## The checklist

| # | The adapter's job | Checks to run against the host's code | Assumptions |
|---|---|---|---|
| W1 | **The axis and unit map** to og's frame (right-handed, +Y up, −Z forward, +X right, metres): one signed permutation of the axes and one scale, fixed per engine | Write the host's up, forward and right as og axes. If the map is a reflection (its determinant is −1), triangle winding reverses and the lattice's rows reverse, so the triangulation diagonal flips (contract §6): state the diagonal after the map. Convert in f64 and round to f32 once | A4, A19 |
| W2 | **The anchor:** the host chooses it (integer metres, chunk-aligned in X and Z, an integer Y datum) and gives every peer the same one in its manifest; og chooses none; it is part of the world identity, so a client with another is refused at the handshake | `WorldManifest::validate` accepts it, and the C ABI does (`OGB_BAD_ANCHOR` otherwise); the terrain's minimum lies at most 500 m below its Y; the spawn points and match area lie within the anchor range. With a world centred near the origin, the anchor is 0 (design §8.1; `OgbWorld-rationale.md` §12) | A13, A24, A25 |
| W3 | **Classify host geometry** into og's categories: what blocks brawlers, what is ignored | Skip movable, simulating and skinned objects unless W9 applies. List every collision category the host has and say where each goes | A15, A22 |
| W4 | **Read heights, never collision:** the host's full-resolution source data on a uniform lattice aligned to og's | Find where the host keeps its heights and holes. Confirm it is not a LOD, not a reduced collision level, and not a window around the camera (R1: Terrain3D's default collision is a 64 m window around the camera; Unreal's landscape collision can be coarser than its heights). Per-quad holes and diagonal flips send that tile through the triangle-mesh fallback (contract §5, §6) | A1, A2, A3, A5, A10, A19 |
| W5 | **Produce any requested chunk rectangle,** asynchronously, deterministically, on the server too, including where the host's own streaming has not loaded | Implement `TerrainProvider`: `request` accepts the chunk rectangles og asks for (contract §3), `poll` returns them. Re-cut the host's tiles with `Chunk::cut_from`. Two runs on two machines must give the same content hashes (contract §7). Measure the production time per chunk | A6, A7, A8, A11, A20, A23 |
| W6 | **The world identity:** fill `WorldManifest` once at start and never change it after | The generator version, the generator parameter hash and the golden hash of chunk (0, 0) come from the provider at start (contract §8). Every peer computes the same identity, or the handshake refuses it | A6, A7 |
| W7 | **The match area and the spawn placements,** from the host's level data | Unreal: `APlayerStart`; Godot: a `Marker3D` group; Unity: a tag (R1). The spawn points go into the manifest (review M-3) | A12, A26 |
| W8 | **Events and commands:** consume the authority-confirmed events; send match commands on the frame thread | Find where the host's gameplay consumes og events. Confirm that only confirmed events drive it: a predicted event may be retracted (task 29). Find where it sends match commands and confirm they leave from the frame thread | — |
| W9 | **The host's dynamic objects:** choose (a) ignore, (b) kinematic statics whose pose is a function of the tick, (c) toggleable statics (a bit in synced state), or (d) one-way effects only | Never feed a body the host simulates into og's statics: it cannot take part in rollback | A15, A22 |
| W10 | **The render origin:** draw relative to the anchor, or compose `local + anchor` with the host's own floating origin | Find the host's render origin. Confirm it composes `local + anchor` in f64, or that it draws relative to the anchor, subtracting it in f64: poses arrive as f32 local plus the f64 anchor, and as f64 world (design §14.1) | A14 |

## Where each engine starts (R1 §4; checks, not facts)

| | Unreal Landscape | Unity Terrain | Godot (HeightMapShape3D, Terrain3D) | Bevy (a host game) |
|---|---|---|---|---|
| Heights to read | each landscape collision component's full-resolution u16 heights and quad flags, never the simple-collision LOD | its heights, a float 0..1 per sample times the terrain height | the shape's f32 map data, or a region's f32 height map | the host game's chunk heights (task 22) |
| Encoding into og | `HeightEncoding::U16` with scale and offset from the actor's Z scale | `HeightEncoding::F32` | `HeightEncoding::F32` | `HeightEncoding::F32` |
| Tiles to re-cut | components of 64, 128 or 256 vertices | tiles of 2ⁿ+1 samples; 257 and 4097 fit no Jolt block size, so re-cut them (the contract's 257 test) | regions of 64–2048 m | og chunks directly |
| Diagonal | per-quad flips (edge-turned quads): triangle mesh for those tiles, or accept and count | undocumented: measure it | Godot mirrors Z | the contract's (A19) |
| Holes | per quad: triangle mesh for those tiles | per quad: triangle mesh | NaN per vertex: og's per-sample holes, exact | none (A10) |
| Frame (W1) | left-handed, Z up, centimetres: a reflection. OGSimulationUnreal's frame conversion already reverses winding for it | left-handed, Y up: flip Z, a reflection | right-handed, Y up, metres: the identity | the identity |
| Large worlds (W10) | double-precision world coordinates: subtract the anchor in f64 | a floating origin: subtract the anchor | an optional double build: subtract the anchor | big_space: compose `local + anchor` |
