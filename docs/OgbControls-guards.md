<!-- SPDX-License-Identifier: BUSL-1.1 -->
# The controls' guards

Prohibitions for `cpp/capi/OgbControls.h`. Each has a tag at its site. Ids are never reused.

<!-- lint-external-ref: onMove -- a handler of og-brawler-unreal's Source/OGBrawlerUnreal/OGBrawlerInputCollectionComponent.cpp, outside this tree -->
<!-- lint-external-ref: Triggered -- Unreal Engine's Enhanced Input ETriggerEvent value, not a name of this tree -->
<!-- lint-external-ref: onAim -- a handler of og-brawler-unreal's Source/OGBrawlerUnreal/OGBrawlerInputCollectionComponent.cpp, outside this tree -->
<!-- lint-external-ref: OGBrawlerInputCollectionComponent.cpp -- og-brawler-unreal's Source/OGBrawlerUnreal file, outside this tree -->
<!-- lint-external-ref: updateGameThreadCache -- a method of og-brawler-unreal's Source/OGBrawlerUnreal/OGBrawlerInputCollectionComponent.cpp, outside this tree -->

## G-01 — the move keys and the left stick are flipped, the right stick is not

- **Site:** `cpp/capi/OgbControls.h`, `flippedYOf` and `asArrivesOf`, and their uses in `LocalControls::apply`.
- **Prohibition:** do not flip the right stick's y, and do not stop flipping the move keys' and the left stick's y.
  Do not flip either stick in the host instead.
- **Consequence:** Unreal's `onMove` and `onMoveStick` store `v.Y * -1` and `onAim` stores `v.Y` as it arrives
  (`OGBrawlerInputCollectionComponent.cpp`). og-brawler's routing reads those conventions, so a changed sign aims or walks
  the brawler mirrored up and down the screen, on the stick scheme that reads it (`OgbControls-rationale.md` §2).
- **Seen failing:** with `asArrivesOf` replaced by `flippedYOf` for the right stick, the golden case
  `OgbControls.The17aDeviceTableThroughSetControlsGivesThePreMoveBytes` fails at its first right-stick row (row 30,
  script frame 15's visualization input).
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
