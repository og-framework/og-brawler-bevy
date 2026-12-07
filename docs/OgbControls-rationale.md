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
<!-- lint-external-ref: DeprojectMousePositionToWorld -- Unreal Engine's APlayerController method (PlayerController.cpp), not a name of this tree -->
<!-- lint-external-ref: Triggered -- Unreal Engine's Enhanced Input ETriggerEvent value, not a name of this tree -->
<!-- lint-external-ref: Completed -- Unreal Engine's Enhanced Input ETriggerEvent value, not a name of this tree -->
<!-- lint-external-ref: SceneViewport.cpp -- Unreal Engine's source file (Engine/Source/Runtime/Engine/Private), not a file of this tree -->
<!-- lint-external-ref: IS_Y_AXIS_REVERSED -- a constant of gilrs-core 0.6.8's Windows backend, a crates.io package, not this tree -->
<!-- lint-external-ref: GamepadAxis::LeftStickY -- a variant of Bevy 0.19.1's GamepadAxis (bevy_input), not a name of this tree -->
<!-- lint-external-ref: RightStickY -- a variant of Bevy 0.19.1's GamepadAxis (bevy_input), not a name of this tree -->
<!-- lint-external-ref: GamepadSettings -- Bevy 0.19.1's gamepad settings component (bevy_input), not a name of this tree -->
<!-- lint-external-ref: ogb_capi_tests -- a CMake target, the add_executable in cpp/CMakeLists.txt; the lint does not index CMake files -->
<!-- lint-external-ref: XInputInterface.cpp -- Unreal Engine's source file (Engine/Plugins/Runtime/Windows/XInputDevice/Source/XInputDevice/Private), not a file of this tree -->
<!-- lint-external-ref: FSceneViewport::OnAnalogValueChanged -- Unreal Engine's viewport method (Engine/Source/Runtime/Engine/Private/Slate/SceneViewport.cpp), not a name of this tree -->
<!-- lint-external-ref: ApplyAxisPropertyModifiers -- Unreal Engine's Enhanced Input function (EnhancedInputSubsystemInterface.cpp), not a name of this tree -->
<!-- lint-external-ref: EnhancedInputSubsystemInterface.cpp -- Unreal Engine's source file (Engine/Plugins/EnhancedInput/Source/EnhancedInput/Private), not a file of this tree -->
<!-- lint-external-ref: Config/DefaultInput.ini -- og-brawler-unreal's input config file, outside this tree -->
<!-- lint-external-ref: DeltaSeconds -- the parameter of Unreal Engine's AActor::Tick, not a name of this tree -->
<!-- lint-external-ref: gamepad.rs -- Bevy 0.19.1's source file (bevy_input/src/gamepad.rs), a crates.io package, not this tree -->
<!-- lint-external-ref: filtered_value -- a local of Bevy 0.19.1's gamepad event system (bevy_input/src/gamepad.rs), not a name of this tree -->
<!-- lint-external-ref: GamepadAxisChangedEvent -- Bevy 0.19.1's gamepad axis event (bevy_input), not a name of this tree -->
<!-- lint-external-ref: Gamepad::right_stick -- Bevy 0.19.1's Gamepad method (bevy_input), not a name of this tree -->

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
| `right_stick` | x right, y up | `noteRightStick((x, 0 − y))`, Unreal's `onAim` behind `SceneViewport.cpp`'s negation of `Gamepad_RightY` (G-04) |
| `look` | mouse motion this frame in pixels, x right, y down | added to the look as (−0.07·x, 0.07·y), Unreal's `onLook` behind the Mouse2D sensitivity and the Look mapping's `Negate` |
| `flags & OGB_CONTROLS_TOGGLE_BLOCK_LOOK` | the block-look key was pressed this frame | `toggleBlockLook`, Unreal's `onBlockLook` on `Started` |
| `OGB_CONTROLS_HOLD_GUARD`, `OGB_CONTROLS_LEFT_ATTACK`, `OGB_CONTROLS_RIGHT_ATTACK` | held | `setHoldGuard`, `setLeftAttack`, `setRightAttack` |
| `scheme` | `OGB_SCHEME_KEEP` (0), or a scheme key pressed this frame (1 to 4) | `g_movementScheme` through og-brawler's control-mode table, as Unreal's `setMovementSchemeFromTable` |
| `flags & OGB_CONTROLS_CURSOR`, `cursor_position` | the window has a cursor, in pixels | `noteCursor`, for the primary player only (`flags & OGB_CONTROLS_PRIMARY`), as Unreal's `IsPrimaryPlayer` test |
| `cursor_ray_origin`, `cursor_ray_direction` | the ray through the cursor, simulation frame relative to the anchor | `mouseAimFromCursorRay<SimAimFrame>`, found exactly when `OGB_CONTROLS_CURSOR` is set |

The signs, with their sources:
- **Unreal hands og-brawler stick up as −y on both sticks.** XInput sends both thumbsticks up-positive
  (`XInputInterface.cpp`, `sThumbLY` and `sThumbRY`), and the Move action's S key is `NegateAndSwizzle` (Y −1) in
  og-brawler's `GameInputMapping.cpp`. `FSceneViewport::OnAnalogValueChanged` (`SceneViewport.cpp`) negates
  `Gamepad_RightY`, and only that key, before Enhanced Input. Unreal's handlers flip the move keys and the left stick
  (`v.Y * -1`) and keep the right stick, already negated. og-brawler's routing reads that "stick up = −y" storage on
  both sticks (`StickRouting.h`'s `inBackStopZone` names stick forward (0, −1)). Task 17b's table missed the viewport's
  negation and took the right stick as it arrives, so Bevy's stick up aimed toward the camera; task 91 found it from
  the user's report and added the negation (G-04).
- **Bevy's sticks are up-positive.** With gilrs 0.11.2 on Windows, gilrs-core 0.6.8's WGI backend multiplies the
  thumbstick Y by −1, and `IS_Y_AXIS_REVERSED` flips it back; XInput is not reversed. So `GamepadAxis::LeftStickY` and
  `RightStickY` are up-positive, like XInput's. bevy_gilrs builds gilrs without its default filters, and Bevy stores a
  stick axis's raw value (bevy_input 0.19.1, `gamepad.rs`: `analog.set(axis, filtered_value.raw)`), so the host reads
  the device's value, as Unreal does. `apply` gives og-brawler Unreal's values: the move keys and the left stick
  flipped (G-01), the right stick negated from +0 (G-04).
- **The mouse.** Bevy's `AccumulatedMouseMotion.delta` has y positive downwards. Unreal's mouse Y is up-positive
  (`SceneViewport.cpp`: `MouseDelta.Y -= CursorDelta.Y`). Enhanced Input puts the Mouse2D axis config first on a mouse
  key's mapping, as a Scalar (`ApplyAxisPropertyModifiers` in `EnhancedInputSubsystemInterface.cpp`; its default
  `input.GlobalAxisConfigMode` 0 applies the config to mouse keys only), and the project's Mouse2D sensitivity is 0.07
  (`Config/DefaultInput.ini`). The Look mapping's `Negate` then negates both axes, so Unreal's look is
  (−0.07·dx, 0.07·dy) with dy the screen's downward motion. `lookUnitsOf` gives the same in Unreal's double arithmetic
  (`unrealLookUnitOf`; its `static_assert` pins the scale). Before task 91 the ABI left out the 0.07, and the mouse
  orbited the camera 14.3 times as fast as Unreal (§7).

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
1. `setCamForward` with the view forward that `ogb_peer_camera` solved the frame before, for every local index the
   camera listed: the director's one view, Solo or Shared (`OgbCapi-rationale.md` §12). Unreal reads
   `PlayerCameraManager->GetCameraRotation()`, the camera's last-frame rotation. For an index the camera did not list,
   with no camera solved yet, or after the camera reset, the sample keeps its last forward (og-brawler's default is
   `simFrame::kForward`).
2. With block-look on, `setMouseAim(0)`. Otherwise `noteCursor` (primary player with a cursor), then `setMouseAim` of
   og-brawler's `mouseAimFromCursorRay<SimAimFrame>(found, ray origin, ray direction, plane point, guard up)`, the call
   Unreal's input component makes since task 79. `found` is whether the controls carried a ray
   (`OGB_CONTROLS_CURSOR`); without one the aim is zero, Unreal's defined behaviour for a failed deprojection. The plane
   point is the render sink's applied position, the capsule centre Unreal uses; with no applied pose the aim is zero
   too. The guard up is og-brawler's `poseFrameOf(...).guardUp`, the visual ground Unreal takes from `vizGround()`.
3. `stageSample(steadySeconds(), loadRoutingSettings())`.
4. `publishSample()`. Unreal publishes at its session's `sampleInput`; og-sim-host's `StdPort::sampleInput` is empty and
   lives in `extern/`, so the ABI publishes right after the stage, on the same frame thread, before the steps.

`ogb_peer_camera` then takes the look and block-look and the aim stick (`takeSoloLookControls`) for og-brawler's
`brawlerCameraDirector::soloCameraInput`, as Unreal's `consumeLookStick` and `soloCameraInput` do. The look accumulates
until the camera takes it, once per peer frame (`OgbCapi-guards.md` G-14). `poseFrameFor` gives a driven brawler's
pose frame the controls' live sample as its local input, so its facing follows `buildAimDirection`.

## 5. Tests (`cpp/capi/tests/OgbControlsTest.cpp` and `OgbInputParityTest.cpp`, `[ogb]`)

| Test | What it shows |
|---|---|
| `OgbControls.The17aDeviceTableThroughSetControlsGivesThePreMoveBytes` | 17a's 84-frame device script, posted each frame through `ogb_peer_set_controls` on a connected client, gives 17a's 168 golden rows byte for byte (the visualization input of each frame and every step's `PlayerInput`). Each frame stores the routing globals with the wrong scheme and carries the real one in `scheme`, so the scheme path is checked on every frame |
| `OgbControls.SchemeKeepLeavesTheMovementSchemeAsItIs` | `OGB_SCHEME_KEEP` |
| `OgbControls.ControlsForAnIndexThatIsNotLiveAreDroppedAndCounted` | indices 1 and 3 with no live player: `OGB_OK`, `local_inputs_dropped` + 2, no collection made |
| `OgbControls.MalformedControlsAreRefused` | each of nine malformed fields is `OGB_INVALID_ARGUMENT` and makes no collection; the 8-byte prefix is `OGB_NOT_IMPLEMENTED` |
| `OgbControls.HeldMoveKeysWalkTheOwnBrawlerThroughTheStep` | a started client holding W for 1.5 s walks its own brawler more than 1 m along −z (the default camera forward) |
| `OgbControls.ACursorMovedUnderBlockLookLeavesTheGamepadLatch` | a held right stick latches the gamepad; a cursor moved 424 px while block-look is on leaves the latch on, and the first stage after block-look ends flips it off (`OgbControls-guards.md` G-02) |
| `OgbControls.AHeldStickOrDpadRelatchesTheGamepadAfterACursorNudge` | a right stick held at 0.9, then the move keys with the D-pad held: a 20 px cursor nudge clears the gamepad latch for one stage, and the next stage's re-note sets it again and keeps it (§3, G-03) |
| `OgbControls.EachPhysicalInputReachesOgBrawlerAsUnrealsPathHandsIt` | the convention table: each physical input (each stick up, down, left and right, a part-way right stick, the mouse up, down, left and right) posted as the ABI's device values reaches og-brawler's sample (both sticks) and look units bit for bit as a model of Unreal's path gives them, the model built from the Unreal source each row's message names; the aim and move directions are the camera's forward for stick up, its back for stick down, and its left and right (G-01, G-04, §2) |
| `OgbControls.AReleasedRightStickNotesUnrealsPositiveZero` | a released right stick is noted as (0, +0), as Unreal's accumulator gives it (G-04) |
| `OgbCamera.TheSoloOrbitsRatesEqualUnrealsAtEveryFrameDelta` | the solo orbit's rates through `LocalControls` and `ogbCamera::Camera` at frame deltas of 1/60, 1/144 and 1/240 s equal the Unreal model's within 2 %, and each other's; at 1/60 they are og-brawler's shipped values (§7) |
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
- **Deadzones.** Neither engine puts a deadzone on the sticks before og-brawler. Bevy's `GamepadSettings` deadzone
  (0.05) and its rescale shape only Bevy's `GamepadAxisChangedEvent`; `Gamepad::right_stick` reads the stored raw value,
  clamped to ±1 and updated on a change of 0.01 or more. Unreal's XInput backend normalises without a filter (its
  thumb deadzone only decides whether an unchanged value is sent again), and Enhanced Input applies the axis config,
  where the gamepad keys carry a 0.25 deadzone, to mouse keys only by default. og-brawler's mapping
  (`GameInputMapping.cpp`) puts no deadzone modifier on the sticks. og-brawler's own deadzones (`g_moveStickDeadzone`,
  `g_aimStickDeadzone`, the camera's `stickDeadzone`) apply on both. Corrected by task 91: this bullet said Bevy
  rescaled the stick.
- **The mouse's source.** Unreal's Mouse2D is the cursor's movement in pixels (`SceneViewport.cpp`), so Windows'
  pointer speed and acceleration shape it while the cursor is free. Bevy's `AccumulatedMouseMotion` is the device's
  raw motion. They agree at Windows' default pointer speed with "Enhance pointer precision" off; not measured on the
  user's host.
- **Pixels.** `noteCursor`'s 8-pixel latch counts physical pixels in Unreal; the Bevy binding sends logical pixels times
  the window's scale factor, the same.
- **Players 1 to 3** take the camera's forward while it lists them (task 57), so their sticks are relative to the
  shared camera on screen.
- **A non-primary player's mouse aim** (gate 18's review, item 3 and F2; task 57).
  - **The ABI follows Unreal:** `apply` keeps a cursor ray for any local index that sends one and notes the cursor only
    with `OGB_CONTROLS_PRIMARY`, as Unreal gates only `noteCursor` on `IsPrimaryPlayer`.
  - **Unreal** runs `DeprojectMousePositionToWorld` for every local player against the shared viewport cursor. While
    the cursor is over the viewport, an idle second Unreal player aims at the cursor on its own ground plane; with no
    cursor, the deprojection fails and `mouseAimFromCursorRay` gives no aim (task 79).
  - **The Bevy binding does the same since task 57:** `bevy_og_brawler`'s `MOUSE_AIM_PROJECTION` is
    `EveryLocalPlayer`, so every Live index's controls carry the one cursor's ray (`BevyOgBrawler-rationale.md` §12).
    Whether the projection becomes primary-only is the user's decision (queue item 18); in Bevy it is that one
    constant.

## 7. The camera rates against Unreal (task 91)

The user's report (2026-12-06): in the mode where the camera can be moved, Bevy's camera moved much faster than
Unreal's and returned to the 60° pitch too quickly. That mode is the solo orbit's look mode: `soloCameraInput` passes
`blockLook` as the orbit's `lookHeld`, and only then do the mouse and the aim stick turn the camera. The Shared view
holds the iso rotation and takes no look input.

**The director is frame-rate independent, and Bevy advanced it as Unreal does.** og-brawler's `integrate` scales the
stick's turn and the look-mode-off return by the frame delta, sums the mouse's motion, and pulls the pitch toward the
target by the yaw turned (`exp` of the yaw over `pullYawDegreesPerEFold`, which composes exactly). `ogb_peer_camera`
steps the director once per peer frame with that frame's `ogb_peer_frame` delta (`OgbCapi-guards.md` G-14), and
`bevy_og_brawler` calls `ogb_peer_frame` once per `PreUpdate` with `Time<Real>`'s delta; Unreal integrates once per
character tick with the tick's `DeltaSeconds`.

**What differed was the feed:** the mouse's look units lacked Unreal's 0.07 (§2), and the right stick's y was not
negated (G-04). `OgbCamera.RatesSurvey` (`[.][ogb_rates]`) prints the rates through `LocalControls` and through the
Unreal model:

| Rate (look mode, shipped settings) | Unreal model, every delta | Bevy before task 91 | Bevy after |
|---|---|---|---|
| full right stick, yaw | 180 °/s | 180 °/s | 180 °/s |
| right stick up, pitch | −110 °/s (looks up) | +80 °/s (looks down, held at the 80° limit) | −110 °/s |
| mouse at 600 px/s, yaw | 105 °/s | 1500 °/s | 105 °/s |
| mouse up at 300 px/s, pitch | −52.5 °/s | −200 °/s (held at the 10° limit) | −52.5 °/s |
| back within 1° of 60° under that mouse yaw, after the stick took the pitch 27.5° up | 0.631 s | 0.086 s | 0.631 s |
| back within 1° of 60° with look mode off, after the same disturbance | 0.294 s | 0.211 s (a 20° disturbance: the inverted stick hit the 80° limit) | 0.294 s |

At 1/60, 1/144 and 1/240 s the rates agree within 0.01 %. The mouse alone (the right stick fixed) still pulls back
to 60° in 0.117 s, 5.4 times as fast, because the pull follows the yaw turned.

**The windowed stand-in agrees.** Task 91 ran a scripted pad and mouse through the windowed client at the default cap
(60 fps) and with `--cap-at off` (about 290 fps, release). Read from `[Standin.Camera]`, the full right stick's yaw,
the stick's pitch, the look-mode-off return and the mouse's yaw are within 0.1 % of the table at both, and the yaw's
step over two frames divided by their time is 180 °/s: one director step a frame, by that frame's delta.

**The pull's cap is per frame, in og-brawler.** `dAttackCameraBehaviour`'s pull is capped at `pullMaxDegPerSec` times
the frame's delta. Mouse motion that arrives in bursts, more frames than reports, can hit that cap in the frames that
carry it, so the pull slows as the frame rate rises. With 10 px every 1/60 s (the stand-in script's mouse), the return
takes 0.631 s at 1/60, 0.651 s at 1/144 and 0.733 s at 1/240 (`OgbCamera.RatesSurvey`), and 0.85 s in the windowed run
at about 290 fps, the same for Bevy and Unreal's feed. A mouse that reports every frame does not hit it. It slows the
camera; it is not the user's report.
