<!-- SPDX-License-Identifier: BUSL-1.1 -->
# The controls' guards

Prohibitions for `cpp/capi/OgbControls.h`. Each has a tag at its site. Ids are never reused.

<!-- lint-external-ref: onMove -- a handler of og-brawler-unreal's Source/OGBrawlerUnreal/OGBrawlerInputCollectionComponent.cpp, outside this tree -->
<!-- lint-external-ref: Triggered -- Unreal Engine's Enhanced Input ETriggerEvent value, not a name of this tree -->
<!-- lint-external-ref: onAim -- a handler of og-brawler-unreal's Source/OGBrawlerUnreal/OGBrawlerInputCollectionComponent.cpp, outside this tree -->
<!-- lint-external-ref: OGBrawlerInputCollectionComponent.cpp -- og-brawler-unreal's Source/OGBrawlerUnreal file, outside this tree -->
<!-- lint-external-ref: updateGameThreadCache -- a method of og-brawler-unreal's Source/OGBrawlerUnreal/OGBrawlerInputCollectionComponent.cpp, outside this tree -->
<!-- lint-external-ref: onMoveStick -- a handler of og-brawler-unreal's Source/OGBrawlerUnreal/OGBrawlerInputCollectionComponent.cpp, outside this tree -->
<!-- lint-external-ref: FSceneViewport::OnAnalogValueChanged -- Unreal Engine's viewport method (Engine/Source/Runtime/Engine/Private/Slate/SceneViewport.cpp), not a name of this tree -->
<!-- lint-external-ref: SceneViewport.cpp -- Unreal Engine's source file (Engine/Source/Runtime/Engine/Private/Slate), not a file of this tree -->
<!-- lint-external-ref: Gamepad_RightY -- Unreal Engine's EKeys gamepad key name, not a name of this tree -->
<!-- lint-external-ref: PlayerInput.cpp -- Unreal Engine's source file (Engine/Source/Runtime/Engine/Private/UserInterface), not a file of this tree -->

## G-01 — the move keys and the left stick are flipped

- **Site:** `cpp/capi/OgbControls.h`, `flippedYOf`, and its uses in `LocalControls::apply`.
- **Prohibition:** do not stop flipping the move keys' and the left stick's y, and do not flip them in the host instead.
- **Consequence:** Unreal's engine hands the move keys and the left stick up-positive, and its `onMove` and `onMoveStick`
  store `v.Y * -1` (`OGBrawlerInputCollectionComponent.cpp`). og-brawler's routing reads stick up as −y, so a changed
  sign walks the brawler mirrored up and down the screen (`OgbControls-rationale.md` §2). The right stick has its own
  rule (G-04).
- **Seen failing:** task 91's mutant in a sibling copy, with `asArrivesOf` for the left stick: the golden case
  `OgbControls.The17aDeviceTableThroughSetControlsGivesThePreMoveBytes` fails at row 32 (script frame 16's
  visualization input), and `OgbControls.EachPhysicalInputReachesOgBrawlerAsUnrealsPathHandsIt` at its left stick rows.
- **What breaks if it moves:** nothing, if the signs move with it; the ABI's documented sign is y up for both sticks.

## G-02 — stage in Unreal's order

- **Site:** `cpp/capi/OgbControls.h`, `LocalControls::stage`.
- **Prohibition:** do not reorder the camera forward, the block-look branch (zero aim, or `noteCursor` then the mouse
  aim) and `stageSample`, and do not note the cursor while block-look is on.
- **Consequence:** `stageSample` copies the live sample and computes its `lastAim` from it. A camera forward or a mouse aim
  set after it reaches the next frame's sample, a frame late. A cursor noted under block-look flips the gamepad latch
  that Unreal leaves alone (`refreshGameThreadCaches` returns before `noteCursor`).
- **Seen failing:** with `noteCursor` moved before the block-look test,
  `OgbControls.ACursorMovedUnderBlockLookLeavesTheGamepadLatch` fails: the cursor moved 424 px under block-look flips
  `lastMoveInputWasGamepad` off, and turning block-look off then flips nothing (the anchor already moved). The golden
  case passes that mutant: 17a's script moves its cursor (frames 20, 53 and 55) but never while block-look is on (frames
  39 to 41, cursor at (700, 360)), and a cursor noted where it already was changes nothing. With `stageSample` moved before the camera
  forward and the aim, the golden case fails at row 25, script frame 12's step: its aim is the older (0.6, 0, −0.8)
  where 17a's table has (−0.8, 0, 0.6).
- **What breaks if it moves:** nothing; the order is Unreal's `updateGameThreadCache`.

## G-03 — note an actuated value on every call, and never a resting zero

- **Site:** `cpp/capi/OgbControls.h`, `actuatedOrChanged`, and its uses in `LocalControls::apply`.
- **Prohibition:** do not note the move keys or a stick when the value is zero and was zero on the last call, and do
  not stop noting an actuated value on each call (noting it only when it changes).
- **Consequence:** Unreal's handlers run every frame an action is actuated (`Triggered`) and not at all at rest. A noted
  zero turns the move keys' +0 into −0 (`0 * -1`), which changes the `PlayerInput` bytes. A held value noted only on
  change leaves the gamepad latch on the mouse after a cursor nudge for as long as the value is held, so the schemes
  that read the latch follow the mouse and not the stick (`OgbControls-rationale.md` §3).
- **Seen failing:** before the test existed, every stick was noted on every call; the golden case's first row differed
  in the move stick's sign bit (`0000000080000000` against `0000000000000000`), and that mutant still fails it. With
  `actuatedOrChanged` reduced to `value != last` (the reviewer's P1), `OgbControls.AHeldStickOrDpadRelatchesTheGamepadAfterACursorNudge`
  fails for the right stick and for the D-pad move keys: the latch stays off the frame after the nudge. The golden
  passes that mutant, because 17a's script never holds a stick or the D-pad while its cursor moves.
- **What breaks if it moves:** nothing.

## G-04 — the right stick's y is negated, from +0

- **Site:** `cpp/capi/OgbControls.h`, `viewportRightStickOf`, and its use in `LocalControls::apply`.
- **Prohibition:** do not pass the right stick's y as it arrives, do not negate it by multiplying by −1, and do not
  negate it in the host instead.
- **Consequence:** Unreal's `FSceneViewport::OnAnalogValueChanged` (`SceneViewport.cpp`) negates `Gamepad_RightY`, and
  only that key, before Enhanced Input sees it; `onAim` then stores `v.Y` as it arrives. So og-brawler gets stick up as
  −y on both sticks. With the y as it arrives, stick up aims toward the camera and the solo orbit's stick pitch is
  inverted: the user's report of 2026-12-06 (task 91). Unreal's key state adds each event to an accumulator that starts
  each frame at +0 (`PlayerInput.cpp`), so a released stick reaches `onAim` as (0, +0); `0.f - y` gives that +0, and
  `y * -1.f` gives −0.
- **Seen failing:** task 91's mutants in a sibling copy. With `asArrivesOf` for the right stick (the code before task
  91), `OgbControls.EachPhysicalInputReachesOgBrawlerAsUnrealsPathHandsIt` fails at its right stick rows,
  `OgbCamera.TheSoloOrbitsRatesEqualUnrealsAtEveryFrameDelta` at the stick pitch (+80 °/s, held at the 80° limit,
  against Unreal's −110 °/s), and the golden case at row 30 (script frame 15's visualization input). With
  `-1.f * stick[1]`, `OgbControls.AReleasedRightStickNotesUnrealsPositiveZero` fails ((0, −0) against (0, 0)), and so
  do the convention table's right stick left and right rows; the golden passes that mutant, because each of 17a's
  releases posts −0, which the multiply also turns into +0.
- **What breaks if it moves:** nothing, if the sign moves with it; the ABI's documented sign is y up for both sticks.
