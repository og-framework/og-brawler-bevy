<!-- SPDX-License-Identifier: BUSL-1.1 -->
# The controls: `ogb_controls` and `cpp/capi/OgbControls.h` (task 17b)

A client host posts each local player's devices with `ogb_peer_set_controls`. The C ABI feeds them into og-brawler's
`brawlerInputCollection::BrawlerInputCollection`, the class Unreal's `UOGBrawlerInputCollectionComponent` owns since
task 17a. It makes the same calls as Unreal, in the same order, so a device state gives the same `PlayerInput` bytes on
both engines. Guards: `OgbControls-guards.md`.

<!-- lint-external-ref: UOGBrawlerInputCollectionComponent -- Unreal's input component class, in og-brawler-unreal's Source/OGBrawlerUnreal/OGBrawlerInputCollectionComponent.cpp, outside this tree -->
<!-- lint-external-ref: onMove -- a handler of og-brawler-unreal's Source/OGBrawlerUnreal/OGBrawlerInputCollectionComponent.cpp, outside this tree -->
<!-- lint-external-ref: onAim -- a handler of og-brawler-unreal's Source/OGBrawlerUnreal/OGBrawlerInputCollectionComponent.cpp, outside this tree -->
<!-- lint-external-ref: onLook -- a handler of og-brawler-unreal's Source/OGBrawlerUnreal/OGBrawlerInputCollectionComponent.cpp, outside this tree -->
<!-- lint-external-ref: onBlockLook -- a handler of og-brawler-unreal's Source/OGBrawlerUnreal/OGBrawlerInputCollectionComponent.cpp, outside this tree -->
<!-- lint-external-ref: updateGameThreadCache -- a method of og-brawler-unreal's Source/OGBrawlerUnreal/OGBrawlerInputCollectionComponent.cpp, outside this tree -->
<!-- lint-external-ref: consumeLookStick -- a method of og-brawler-unreal's input component, outside this tree -->
<!-- lint-external-ref: vizGround -- a method of og-brawler-unreal's UOGBrawlerSimulatableComponent, outside this tree -->
<!-- lint-external-ref: IsPrimaryPlayer -- Unreal Engine's ULocalPlayer method, not a name of this tree -->
<!-- lint-external-ref: impl/review_B4_17b.md -- task 17b's review in the initiative's workspace, outside this repository -->
<!-- lint-external-ref: impl/gates/UE-EQ2/review.md -- gate 18's review in the initiative's workspace, outside this repository -->
<!-- lint-external-ref: DeprojectMousePositionToWorld -- Unreal Engine's APlayerController method (PlayerController.cpp), not a name of this tree -->
<!-- lint-external-ref: Triggered -- Unreal Engine's Enhanced Input ETriggerEvent value, not a name of this tree -->
<!-- lint-external-ref: Completed -- Unreal Engine's Enhanced Input ETriggerEvent value, not a name of this tree -->
<!-- lint-external-ref: SceneViewport.cpp -- Unreal Engine's source file (Engine/Source/Runtime/Engine/Private), not a file of this tree -->
<!-- lint-external-ref: IS_Y_AXIS_REVERSED -- a constant of gilrs-core 0.6.8's Windows backend, a crates.io package, not this tree -->
<!-- lint-external-ref: GamepadAxis::LeftStickY -- a variant of Bevy 0.19.1's GamepadAxis (bevy_input), not a name of this tree -->
<!-- lint-external-ref: RightStickY -- a variant of Bevy 0.19.1's GamepadAxis (bevy_input), not a name of this tree -->
<!-- lint-external-ref: GamepadSettings -- Bevy 0.19.1's gamepad settings component (bevy_input), not a name of this tree -->
<!-- lint-external-ref: ogb_capi_tests -- a CMake target, the add_executable in cpp/CMakeLists.txt; the lint does not index CMake files -->

## 1. Who owns what

- **`ogbControls::LocalControls`**, one per local brawler, keyed by sim id in `ogb_peer::controls`. It is created by the
  first `ogb_peer_set_controls` for that brawler, or when `adoptRoster` asks for the brawler's input provider. It is
  erased once the roster no longer lists the brawler as local (`sweepControls`, each client frame). So a local entity
  holds one collection from its roster Add to its Remove.
- **The provider** (`localProviderOf`, `OgbCapi-guards.md` G-19) holds a `shared_ptr` to the controls and the brawler's
  mailbox provider. Once the brawler has been driven by controls, each step reads
  `buildPlayerInput(acquireLatestSample(), step.getTick(), cache, loadRoutingSettings())`, Unreal's step-thread call.
  Before that it reads the mailbox, so `ogb_peer_set_scripted_input` keeps working for a brawler no host drives by
  controls. Once driven, the brawler's scripted input is ignored.
- **`driven`** is an atomic flag that `apply` sets. The step thread reads it in the provider; the frame thread reads it
  everywhere else.

## 2. The fields and their signs

| Field | Meaning | Becomes |
|---|---|---|
| `flags & OGB_CONTROLS_BOUND` | the player has devices | `setBound` (Unreal: the component has an input component) |
| `move_keys` | the move keys or D-pad, x right, y forward | `noteMoveKeys((x, -y), dpadHeld)` with `dpadHeld` the `OGB_CONTROLS_DPAD_HELD` flag, Unreal's `onMove` (`v.Y * -1`) |
| `left_stick` | x right, y up | `noteLeftStick((x, -y))`, Unreal's `onMoveStick` (`v.Y * -1`) |
| `right_stick` | x right, y up | `noteRightStick((x, y))`, Unreal's `onAim` (as it arrives) |
| `look` | mouse motion this frame, x right, y down | added to the look as (−x, y), Unreal's `onLook` behind the Look mapping's `Negate` |
| `flags & OGB_CONTROLS_TOGGLE_BLOCK_LOOK` | the block-look key was pressed this frame | `toggleBlockLook`, Unreal's `onBlockLook` on `Started` |
| `OGB_CONTROLS_HOLD_GUARD`, `OGB_CONTROLS_LEFT_ATTACK`, `OGB_CONTROLS_RIGHT_ATTACK` | held | `setHoldGuard`, `setLeftAttack`, `setRightAttack` |
| `scheme` | `OGB_SCHEME_KEEP` (0), or a scheme key pressed this frame (1 to 4) | `g_movementScheme` through og-brawler's control-mode table, as Unreal's `setMovementSchemeFromTable` |
| `flags & OGB_CONTROLS_CURSOR`, `cursor_position` | the window has a cursor, in pixels | `noteCursor`, for the primary player only (`flags & OGB_CONTROLS_PRIMARY`), as Unreal's `IsPrimaryPlayer` test |
| `cursor_ray_origin`, `cursor_ray_direction` | the ray through the cursor, simulation frame relative to the anchor | `mouseAimOnGround<SimAimFrame>` |

The signs, with their sources:
- **Unreal's sticks and keys are up-positive.** Enhanced Input's `Gamepad_LeftY` and `Gamepad_RightY` are up-positive,
  and the Move action's S key is `NegateAndSwizzle` (Y −1) in og-brawler's `GameInputMapping.cpp`. Unreal's handlers
  flip the move keys and the left stick (`v.Y * -1`) and keep the right stick.
- **Bevy's sticks are up-positive.** With gilrs 0.11.2 on Windows, gilrs-core 0.6.8's WGI backend multiplies the
  thumbstick Y by −1, and `IS_Y_AXIS_REVERSED` flips it back; XInput is not reversed. So `GamepadAxis::LeftStickY` and
  `RightStickY` are up-positive, like Unreal's, and the ABI takes them as they arrive.
- **The mouse.** Bevy's `AccumulatedMouseMotion.delta` has y positive downwards. Unreal's mouse Y is up-positive
  (`SceneViewport.cpp`: `MouseDelta.Y -= CursorDelta.Y`), and the Look mapping's `Negate` negates both axes, so Unreal's
  look is (−dx, dy) with dy the screen's downward motion. `lookUnitsOf` gives the same.

`ogb_controls` is validated whole before it is used: no unknown flag, a scheme of at most 4, every float finite
(`OGB_INVALID_ARGUMENT`).

## 3. When a device is noted

Unreal binds Move, MoveStick and Aim on `Triggered` and `Completed`. A handler runs each frame while the action is
actuated, and once with zero on release. It never runs for a stick that stays at rest. The ABI is level-based: the host
posts every device every frame. `apply` notes a stick or the move keys when the value is not zero or has changed
(`actuatedOrChanged`, G-03), which is the same set of calls. The difference shows in the bytes: before any press,
Unreal's move keys hold +0, and after a release they hold −0 (`0 * -1`). Noting a resting zero would turn the first
+0 into −0, and the golden's first row then differs (§5).

Noting a held stick again each frame is not idempotent, and it is load-bearing. `noteCursor` can clear the gamepad
latch between two notes: a cursor moved 8 px or more from its anchor gives `lastInputWasGamepadAfterCursor` →
`{false, cursor}`. The next frame's re-note (`lastInputWasGamepadAfterStick` returns `prev || |stick| > deadzone`;
`noteMoveKeys` returns the D-pad state while a key is pressed) sets the latch to the gamepad again, and `noteCursor` then
keeps it (anchor = cursor, distance 0). Unreal's `Triggered` re-runs `onMove`, `onMoveStick` and `onAim` every frame, so
it re-latches the same way. Noting a held value only when it changes would leave the latch on the mouse for as long as the
value is held (G-03; `OgbControls.AHeldStickOrDpadRelatchesTheGamepadAfterACursorNudge`).

The buttons are levels (`set*` each frame). The block-look toggle and the scheme are edges: the host sets them only
on the frame of the press.

## 4. The per-frame path

On a started client, `ogb_peer_frame` stages and publishes every driven brawler's sample before `host->frame` runs its
steps (`stageControls`, `OgbCapi-guards.md` G-20). For each one, in Unreal's `updateGameThreadCache` order:
1. `setCamForward` with the eye forward that `ogb_peer_camera` solved for this local index the frame before.
   Unreal reads `PlayerCameraManager->GetCameraRotation()`, the camera's last-frame rotation. With no camera solved yet,
   or after the camera reset, the sample keeps its last forward (og-brawler's default is `simFrame::kForward`).
2. With block-look on, `setMouseAim(0)`. Otherwise `noteCursor` (primary player with a cursor), then `setMouseAim` of
   `mouseAimOnGround<SimAimFrame>(ray, plane point, guard up)`. The plane point is the render sink's applied position,
   the capsule centre Unreal uses. The guard up is og-brawler's `poseFrameOf(...).guardUp`, the visual ground Unreal
   takes from `vizGround()`. With no ray (no `OGB_CONTROLS_CURSOR`) or no applied pose, the aim is zero. That is
   Unreal's defined behaviour for a failed deprojection once task 79 lands; before it, Unreal read uninitialized locals
   there (gate 18's review, item 3). It does not describe a non-primary player while Unreal has a cursor (§6).
3. `stageSample(steadySeconds(), loadRoutingSettings())`.
4. `publishSample()`. Unreal publishes at its session's `sampleInput`; og-sim-host's `StdPort::sampleInput` is empty and
   lives in `extern/`, so the ABI publishes right after the stage, on the same frame thread, before the steps.

`ogb_peer_camera` then takes the look and block-look and the aim stick (`takeSoloLookControls`) for og-brawler's
`brawlerCameraDirector::soloCameraInput`, as Unreal's `consumeLookStick` and `soloCameraInput` do. The look accumulates
until the camera takes it, once per peer frame (`OgbCapi-guards.md` G-14). `poseFrameFor` gives a driven brawler's
pose frame the controls' live sample as its local input, so its facing follows `buildAimDirection`.

## 5. Tests (`cpp/capi/tests/OgbControlsTest.cpp`, `[ogb]`)

| Test | What it shows |
|---|---|
| `OgbControls.The17aDeviceTableThroughSetControlsGivesThePreMoveBytes` | 17a's 84-frame device script, posted each frame through `ogb_peer_set_controls` on a connected client, gives 17a's 168 golden rows byte for byte (the visualization input of each frame and every step's `PlayerInput`). Each frame stores the routing globals with the wrong scheme and carries the real one in `scheme`, so the scheme path is checked on every frame |
| `OgbControls.SchemeKeepLeavesTheMovementSchemeAsItIs` | `OGB_SCHEME_KEEP` |
| `OgbControls.ControlsForAnIndexThatIsNotLiveAreDroppedAndCounted` | indices 1 and 3 with no live player: `OGB_OK`, `local_inputs_dropped` + 2, no collection made |
| `OgbControls.MalformedControlsAreRefused` | each of nine malformed fields is `OGB_INVALID_ARGUMENT` and makes no collection; the 8-byte prefix is `OGB_NOT_IMPLEMENTED` |
| `OgbControls.HeldMoveKeysWalkTheOwnBrawlerThroughTheStep` | a started client holding W for 1.5 s walks its own brawler more than 1 m along −z (the default camera forward) |
| `OgbControls.ACursorMovedUnderBlockLookLeavesTheGamepadLatch` | a held right stick latches the gamepad; a cursor moved 424 px while block-look is on leaves the latch on, and the first stage after block-look ends flips it off (`OgbControls-guards.md` G-02) |
| `OgbControls.AHeldStickOrDpadRelatchesTheGamepadAfterACursorNudge` | a right stick held at 0.9, then the move keys with the D-pad held: a 20 px cursor nudge clears the gamepad latch for one stage, and the next stage's re-note sets it again and keeps it (§3, G-03) |
| `OgbControls.ThisFramesControlsReachThisFramesSteps` | on a started client at rest, forward move keys posted before one `ogb_peer_frame` are in the `moveDirectionWorld` of that frame's last step (`OgbCapi-guards.md` G-20); a forward frame that runs no step is retried after four rest frames |

The golden includes 17a's test file with `WITH_LOW_LEVEL_TESTS` defined, so the script, `kPreMoveRows` and
`inputBytesOf` are 17a's own. Its five `[InputPackaging][InputCollection]` cases are compiled into `ogb_capi_tests` too,
outside `[ogb]`. The script stages through `LocalControls::stage` with the script's camera forward and mouse aim
(`localControlsOf`, a C++ seam, not ABI), because a script frame fixes both.

`LocalControls::stepRecord` is the second seam: the number of steps its provider has built and the last `PlayerInput`
it returned, behind a mutex, since the provider runs on the step thread and the test reads on the frame thread. A
client's steps run inside `host->frame` (`StepThreading` is `Inline` or `FrameBounded` for a client; only an authority
runs `FreeRunning`), so after `ogb_peer_frame` returns the record holds that frame's steps.

## 6. Known differences from Unreal

- **Units.** `AimPlane`'s tolerances (`kParallelTolerance`, `kZeroAimTolerance`, 1e-4) are unit-free numbers. Unreal
  gives them centimetres and the ABI metres, so the zero-aim radius is 0.1 mm here and 0.001 mm in Unreal.
- **Deadzones.** Bevy's `GamepadSettings` rescales a stick past its 0.05 deadzone before the host reads it.
  og-brawler's Unreal mapping (`GameInputMapping.cpp`) puts no deadzone modifier on the sticks; whatever Unreal's
  engine-level axis settings do before Enhanced Input was not checked. og-brawler's own deadzones
  (`g_moveStickDeadzone`, `g_aimStickDeadzone`) apply on both.
- **Pixels.** `noteCursor`'s 8-pixel latch counts physical pixels in Unreal; the Bevy binding sends logical pixels times
  the window's scale factor, the same.
- **Players 1 to 3** have no camera until task 57, so their camera forward stays `simFrame::kForward`.
- **A non-primary player's mouse aim** (`impl/review_B4_17b.md` F3; gate 18's review, `impl/gates/UE-EQ2/review.md`,
  item 3 and F2).
  - **The ABI follows Unreal:** `apply` keeps a cursor ray for any local index that sends one and notes the cursor only
    with `OGB_CONTROLS_PRIMARY`, as Unreal gates only `noteCursor` on `IsPrimaryPlayer`.
  - **The Bevy binding sends a cursor for local index 0 only** (`controls_of`, task 17's "keyboard and mouse drive the
    primary player only"). So players 1 to 3 have no ray, and `mouseAimOnPresentedGround` gives them zero aim. With no
    input their latch stays on the mouse (`false`), no hold rule applies, and `stickRouting::aimDirection` falls through
    to `normalize(flatten(camForward))`: world (0, 0, −1) until task 57 gives them a camera.
  - **Unreal** runs `DeprojectMousePositionToWorld` for every local player against the shared viewport cursor. While
    the cursor is over the viewport, an idle second Unreal player aims at the cursor on its own ground plane; Bevy's does
    not. With no cursor, Unreal's deprojection fails: today it reads uninitialized locals (gate 18's "an idle second
    player aims right"), and task 79 makes it "no aim", which is what Bevy gives.
  - So Bevy matches Unreal's defined no-cursor behaviour and differs where Unreal has a cursor. Whether Unreal's
    projection becomes primary-only is the user's decision (gate 18's F2, queue item 18).
