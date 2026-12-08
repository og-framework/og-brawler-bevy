<!-- SPDX-License-Identifier: BUSL-1.1 -->
# The visualization draw list: `ogb_present`'s views and `cpp/capi/OgbPresent.h` (task 19)

A started client visualizes every listed brawler on the frame thread, with og-brawler's `visualizeBrawler` and a
`vizDrawList::BasicDrawListRenderer` over its own viz world, the calls Unreal's `UOGBrawlerSimulatableComponent` makes
from its tick. og-brawler-bevy transcribes nothing: the draw list is og-brawler's, and the C ABI copies it into flat
buffers that `ogb_peer_present` returns as views. Guards: `OgbPresent-guards.md`; the frame-path guard is
`OgbCapi-guards.md` G-21.

<!-- lint-external-ref: UOGBrawlerSimulatableComponent -- Unreal's simulatable component, in og-brawler-unreal's Source/OGBrawlerUnreal/OGBrawlerSimulatableComponent.cpp, outside this tree -->
<!-- lint-external-ref: initializeWithManager -- a member of og-brawler-unreal's UOGBrawlerSimulatableComponent, outside this tree -->
<!-- lint-external-ref: lengthToUe -- og-simulation-unreal's ueFrame conversion, used by og-brawler-unreal's DAttackCircularVisualizationUImpl.cpp, outside this tree -->
<!-- lint-external-ref: DeltaTime -- the tick parameter of og-brawler-unreal's TickComponent, outside this tree -->
<!-- lint-external-ref: Retry -- og-brawler-unreal's ueSimulatableOwnerRegistration::Initialization value, outside this tree -->

## 1. The ABI (additive)

- `OGB_VIZ_OP_LINE` … `OGB_VIZ_OP_SOLID_BOX` are `vizDrawList::VizOp`'s values; `OgbPresent.h` asserts them value for
  value.
- Nine element structs: `ogb_viz_command` (op, owner, index, in submission order), `ogb_viz_vertex`, `ogb_viz_line`,
  `ogb_viz_arc`, `ogb_viz_batch`, `ogb_viz_sphere`, `ogb_viz_point`, `ogb_viz_box` and `ogb_viz_timed_sphere`. Each is
  og-brawler's struct field for field, with the colour as four sRGB8 bytes and `glm` vectors as float arrays; a box's
  rotation is the `glm::mat3`, column-major. Positions are the simulation frame, metres relative to the anchor, like a
  pose frame's root. A line's thickness is in metres (Unreal converts it with `lengthToUe`). Indices are into
  `vertices`, not relative to a batch. An arc's segments are lines: `lines[first_line .. first_line + line_count]`.
  `include/og_brawler.h` asserts every size and alignment.
- `ogb_present` grew from 24 to 168 bytes: after the poses come the ten view pointers, their counts, `overflow_count`
  (commands refused this frame), `viz_brawler_count` (brawlers visualized this frame), `viz_frame` (visualized frames so
  far) and `overflow_total`. `ogb_peer_present` accepts the 24-byte struct of task 16 and writes its poses only, never a
  byte past 24; the 8-byte prefix is still `OGB_NOT_IMPLEMENTED`. With the full size it zeroes the tail and then writes the
  views of a started client that has visualized; the authority, and a client before its first visualized frame, get
  null views, zero counts and `viz_frame` 0.
- A view stays valid until the peer's next `ogb_peer_frame`, which rewrites the buffers in place, or its destruction. A
  pointer is null when its count is zero.

`tools/gen_bindings.ps1` regenerated the bindings: only the new items and `ogb_present`'s size line changed, and its `-Check` then reports them equal.

## 2. The frame path (`cpp/capi/OgbCapi.cpp`)

`ogb_peer_frame` of a started peer runs `serviceWorld`, then `visualizeBrawlers`:

1. `VizSession` adapts the session runtime to `visualizeBrawler`'s session: `hasGameThreadVizWorld` is "the manager is
   built and runs prediction", which is false on the authority, so the authority draws nothing; `runtime`,
   `editVizQuery` and `getVizReader` are the runtime's.
2. The brawlers are the roster's listed sim ids, ascending. Unreal draws from each character's component tick;
   ascending sim id is this port's order.
3. A brawler's states are made once, the first frame its display state exists and its physics slot is known.
   og-brawler's `registerVizVolumes` builds the target-visualization query volume's descriptor (a sphere of twice the
   attack circle's outer radius, `bodyAndGuard`, routed as `queryRouting`, the descriptor of Unreal's
   `initializeWithManager`) and hands it to `vizStatesFor`'s registrar. The registrar looks up the brawler's physics
   slot and registers the volume with the runtime's `registerVizVolume`, and the target, aim and block-prediction states
   are built over it, as Unreal does. `vizStatesFor` stores the states, and counts the volume, only when the
   registration succeeded. A brawler whose slot is not yet known is skipped and retried the next frame (Unreal's
   `Retry`). The runtime has no unregister, so the states are kept while the brawler is listed (G-21); a brawler that
   leaves the roster drops its states and its volume stays registered.
4. The local input: a local player driven by `ogb_peer_set_controls` gives the 17b `LocalControls` (aim direction and
   `visualizationInput`, the live sample's `buildLatestVisualizationInput`); a local player driven by
   `ogb_peer_set_scripted_input` gives the last posted `PlayerInput` and its aim; a remote brawler gives none. Unreal
   passes the character's input collection for every character, and a remote one has no input component;
   `visualizeBrawler` reads the input only when `hasInputComponent()` is true, so none is the same draw.
5. The options are `PresentationOptions{}`: movement visualization off, legacy range arcs off, the default facing rule,
   the defaults of Unreal's cvars. The delta is the frame's delta, Unreal's tick `DeltaTime`.

`ogbPresent::peerVizOf`, `vizStateCountOf`, `vizVolumeCountOf` and `vizInputCountsOf` are test seams, like 17b's
`localControlsOf`.

## 3. `BasicPeerViz` (`cpp/capi/OgbPresent.h`)

One per client peer, made on its first visualized frame. It holds og-brawler's `BasicVizDrawList` and
`BasicTimedPrimitives` and the ten ABI buffers, all built with one allocator and reserved at construction to
`vizDrawList::kDefaultCapacity` (eight brawlers of `kPerBrawlerCapacity`; the timed spheres to its sphere count) (G-01).
Per frame:

- `begin` ages the timed spheres by the previous frame's delta and clears the list (G-02).
- `visualize` runs `visualizeBrawler` once per brawler into the shared list, owner = the brawler's storage key.
- `end` collects this frame's timed spheres, adds the list's refusals and the timed spheres' new refusals to this frame's
  overflow and the total, and copies the list and the live timed spheres into the ABI buffers.

A sphere drawn with a positive lifetime is in both `spheres` (this frame) and `timed_spheres` (until it runs out);
`keep` merges a redraw of the same sphere and keeps the longer remaining time, so a timed sphere's remaining seconds are
at least the lifetime it was last drawn with. A host draws the spheres whose lifetime is zero or less from `spheres` and
the live ones from `timed_spheres`.

## 4. Tests (`cpp/capi/tests/OgbPresentTest.cpp`, `[ogb]`)

The file includes og-brawler-tests' `PresentationDrawListTest.cpp` under `WITH_LOW_LEVEL_TESTS`, as `OgbControlsTest.cpp`
includes the input golden.

| Case | Checks | Seen failing (task 19 mutant) |
|---|---|---|
| `TheAbiViewsHashToOgBrawlerTestsRecordedDrawListHashes` | each of og-brawler-tests' 117 scenarios through `BasicPeerViz` and its ABI view: the view's FNV hash, computed over the ABI structs the way `hashOfList` hashes the list, equals `kRecordedListHashes`; command counts equal | C1 line colour dropped; C2 arc half angle written as the radius |
| `TheDrawListAndTheAbiBuffersAllocateNothingAfterConstruction` | 120 frames of the eight-brawler crowd with og-brawler-tests' counting allocator: zero draw-list and ABI allocations after construction; every fresh timed sphere published with at least its lifetime; no overflow | C3 vertex buffer not reserved; C4 timed spheres aged after `collect` |
| `AListTooSmallForTheCrowdCountsEveryRefusedCommand` | one brawler's capacity, eight brawlers drawn: every frame overflows, `overflow_total` is the sum, the counts stay within the capacity | C5 total not summed |
| `PresentBeforeTheFirstFrameGivesEmptyViewsAndTheTaskSixteenSizeKeepsItsTail` | a created client: null views and zero counts over a 0xAB-filled struct; the 24-byte struct's tail untouched | C6 tail written for 24 bytes; C7 tail not cleared |
| `AStartedClientDrawsItsBrawlersAttackGuardAndProjectileIntoStableBuffers` | a client driven by `ogb_peer_set_controls`: idle, left attack, guard, back + right attack; every view hashes as the list; the ABI buffers keep their data pointers and capacities; one state set and one volume; the driven input every frame | C9 states rebuilt every frame (G-21); C11 controls ignored; C12 no visualization in the frame |
| `AScriptedClientVisualizesItsBrawlerWithItsScriptedInput` | a client driven by `ogb_peer_set_scripted_input` visualizes with its scripted input | C10 scripted input not kept |
| `AnAuthorityDrawsNothing` | the authority's views stay empty and it never makes a `BasicPeerViz` | C8 `hasGameThreadVizWorld` without `runsPrediction` (aborts in `forEachRosterEntry`'s `OG_CHECK`, the authority has no client roster) |

The allocation case also counts the global `operator new` on the frame thread (a thread-local gate in the test
executable): og-brawler's visualizations allocate about 573 times a frame for eight brawlers (`std::vector`s inside
`visualizeBrawler`'s callees). That is og-brawler's code, reported here and left to it.

The recorded hashes are MSVC's, the compiler of both og-brawler-tests' UBT run and this repository's CMake build.

## 5. What is not covered

- No og-brawler visualization draws a point or a solid box (the one box call is commented out in
  `DAttackTargetVisualizationTwo.h`), so the golden holds none; their copies are field for field and untested by data.
- A brawler that leaves the roster keeps its registered volume (no unregister exists); no test removes a brawler.
- Guard and hit visualizations that need a second brawler (target, block prediction, hit spheres) are covered by the
  golden's scenarios and the crowd, not by a two-client run.
