<!-- SPDX-License-Identifier: BUSL-1.1 -->
# The solo orbit camera: `OgbCamera.h`, `OrbitCameraView.h` and their tests

For `cpp/capi/OgbCamera.h`, `cpp/capi/OrbitCameraView.h` and `cpp/capi/tests/OgbCameraTest.cpp` (og-brawler-bevy task
16). Since task 17b both compile against og-brawler's `OGBrawler/Presentation/OrbitCameraView.h`, which task 48 lifted
from this tree's copy (the two bodies are equal); the copy here is no longer included, and task 57 removes it. The C ABI that runs the camera, `ogb_peer_camera`, is in `OgbCapi-rationale.md` §12; the Bevy side is in
`BevyOgBrawler-rationale.md` §11. Only the solo camera is here: one local player, the camera Unreal's
`AOGBrawlerUECharacter` owns. The shared camera of local co-op is task 57's.

<!-- lint-external-ref: AOGBrawlerUECharacter -- Unreal's brawler character class, in og-brawler-unreal (Source/OGBrawlerUnreal/OGBrawlerUECharacter.cpp), not a file of this tree -->
<!-- lint-external-ref: USpringArmComponent -- Unreal Engine's spring arm component, not a file of this tree -->
<!-- lint-external-ref: AspectRatio_MaintainXFOV -- Unreal Engine's aspect-ratio constraint value, not a name of this tree -->
<!-- lint-external-ref: ECC_Camera -- Unreal Engine's camera collision channel, not a name of this tree -->
<!-- lint-external-ref: FRotator -- Unreal Engine's rotator type, not a name of this tree -->
<!-- lint-external-ref: getBlockLook -- a method of og-brawler-unreal's input collection, not a name of this tree -->
<!-- lint-external-ref: OGBrawlerUECharacter.cpp -- og-brawler-unreal's file (Source/OGBrawlerUnreal), read at commit 622489a; not a file of this tree -->
<!-- lint-external-ref: applyCameraStateToBoom -- a method of AOGBrawlerUECharacter in og-brawler-unreal, not a name of this tree -->
<!-- lint-external-ref: FRotationMatrix -- Unreal Engine's rotation matrix type, not a name of this tree -->
<!-- lint-external-ref: bDoCollisionTest -- a property of Unreal Engine's USpringArmComponent, not a name of this tree -->
<!-- lint-external-ref: ProbeSize -- a property of Unreal Engine's USpringArmComponent, not a name of this tree -->
<!-- lint-external-ref: PerspectiveProjection::fov -- a field of Bevy's perspective projection (bevy_camera) -->

## 1. Unreal's tick, step by step

The camera's state machine is og-brawler's `dAttackCameraBehaviour` (`DAttackCamera.h`), which Unreal already calls.
`ogbCamera::Rig::step` calls it in the order `AOGBrawlerUECharacter`'s tick does (og-brawler-unreal at `622489a`,
`OGBrawlerUECharacter.cpp`, its tick and `applyCameraStateToBoom`), so the same inputs give the same state:

| Step | Unreal | `Rig::step` |
|---|---|---|
| seed, once | `seedFromUERotation(iso pitch, iso yaw, settings)` | the same, on the first step after a `reset` |
| target pitch | `pitchDegFromUEPitchDegrees(iso pitch, settings)` | the same |
| ground up | the brawler's viz ground: `guardUp` mapped to Unreal's axes, `supported` | the pose frame's `guard_up` and SUPPORTED flag (`ueDirectionOfSim`) |
| target up | `cameraTargetUp(groundUp, supported)` | the same |
| integrate | `integrate(DeltaSeconds, input, settings, state)`; the input's first field is `getBlockLook()`, then the look units (x signed by the invert cvar), the aim stick with y negated, the target pitch, the two ups, `supported` and `yawDegFromUEYawDegrees(iso yaw)` | the same fields; the delta is the peer's last frame period (§5) |
| boom rotation | `worldView(state, settings)`, then an `FRotator` of pitch −view pitch, yaw view yaw, roll 0 on the spring arm | `worldView`, then `orbitCameraView::eyePose` (§2) |
| boom length | `boomLength(state pitch, target pitch, settings)` | the same, in centimetres, then metres |
| field of view | `horizontalFovDeg(fovAtPitch(…), fovAxis, aspect)` into the camera's `FieldOfView` | the same, and `verticalFovDeg` of it (§3) |

Unreal's defaults, which `Settings` takes: the iso rotation pitch −60°, yaw 0° (`kIsoPitchDeg`, `kIsoYawDeg`), and
`OrbitCameraSettings`' own defaults (a 2500 cm boom at the target pitch, a 40° fov on the shorter axis).

## 2. From the boom to the eye: `OrbitCameraView.h`

Unreal's spring arm puts the camera at its end, looking along the arm's rotation: eye = pivot − forward × arm length,
and the camera's axes are the rotator's. `eyePose` does the same arithmetic in double, in the sim frame:

- `ueRotatorAxes(pitch, yaw)` is `FRotationMatrix` of a rotator with roll 0: x = (cos p cos y, cos p sin y, sin p),
  y = (−sin y, cos y, 0), z = (−cos y sin p, −sin y sin p, cos p).
- The arm's rotator has pitch −view pitch and yaw view yaw, so `eyePose` passes `-viewPitchDeg` and `viewYawDeg`.
- `simDirectionOfUe` maps Unreal's x, y, z (forward, right, up) to `simFrame::kForward`, `kRight` and `kUp`;
  `ueDirectionOfSim` is its inverse, dot products with the same three axes.
- Unreal's centimetres become metres through `simFrame::kUeCentimetresPerUnit` (100).
- The rotation is the basis (right, up, −forward): Bevy's camera looks along its local −z, with y up.

`OgbCamera.TheEyeIsUnrealsSpringArmEndAtFourCorners` checks the eye and the forward against a hand-written spring arm in
Unreal's axes at four rotations and boom lengths, mapped to the sim frame only at the end.

## 3. The field of view

Unreal's camera keeps its horizontal angle (`AspectRatio_MaintainXFOV`), and `horizontalFovDeg` gives that angle for the
viewport's aspect. Bevy's `PerspectiveProjection::fov` is the vertical angle, so `step` returns
`verticalFovDeg(horizontal, aspect)` in radians: 2·atan(tan(h/2) / aspect). At 16:9 with the defaults, the horizontal angle
is 2·atan(tan 20° × 16/9) = 65.81°. The view also carries the horizontal angle, so a test can compare it with Unreal's
without converting back.

## 4. Camera collision

Unreal's spring arm tests collision by default (`USpringArmComponent`: `bDoCollisionTest` true, `ProbeSize` 12 cm, channel
`ECC_Camera`, no lag), and og-brawler-unreal overrides none of these. The rig sweeps a sphere of
`probeRadiusMetres` (0.12 m, `kSpringArmProbeRadiusMetres`) from the pivot to the desired eye. On a hit at fraction f the
eye is pivot + (eye − pivot) × f and the view is marked collided; `desiredEye` keeps the unswept eye. A boom of 0 is
not swept. The sweep itself is the caller's: `step` takes it as a function of (from, delta) that returns the hit
fraction, so the rig has no physics dependency and the tests can count or disable it.

The ABI's sweep runs on the frame thread against the client's viz world (`OgbCapi-rationale.md` §12). The pivot is the
pose frame's root, the capsule centre, which is where Unreal's spring arm is attached (the character's root component).

## 5. What the rig does not have yet

- **Look and aim input** (`blockLook`, `lookUnits`, `aimStick`) come from the local player's controls since task 17b
  (`OgbControls-rationale.md` §4), and stay zero for a player no host drives by controls. The rig builds its orbit input
  with og-brawler's `brawlerCameraDirector::soloCameraInput`, the call Unreal's camera makes. With `blockLook` false, `integrate` turns the frame up back toward world up at `return_deg_per_sec` and, on a slope of 15°
  or more (`kSlopeYawMinSlopeDeg`), after a dwell, eases the yaw up-slope (the `slope_yaw_*` settings; a rate of 0 holds
  the yaw).
- **The delta** is the peer's last `ogb_peer_frame` period, not a render delta: the camera steps once per peer frame.

## 6. Tests

| Test | What it shows |
|---|---|
| `OgbCamera.TheEyeIsUnrealsSpringArmEndAtFourCorners` | §2 |
| `OgbCamera.TheRigSeedsAtTheIsoRotationAndGivesTheVerticalFovOfUnrealsHorizontalOne` | the seed lands on the iso rotation (view pitch 60°, yaw 0°), and the vertical fov turns back into Unreal's horizontal one within 0.01° |
| `OgbCamera.WalkingUpASlopeWithTheBoomBehindTheBrawlerTheEyeNeverEndsInsideTheTerrain` | a client brawler walks up a 20° ramp with the camera behind it (iso yaw −90°, aim −x, `slope_yaw_deg_per_sec` 0): the unswept eye goes more than 1 m under the ramp, the swept eye never goes under it |
| `OgbCamera.WithTheSweepOffTheSameWalkPutsTheEyeUnderTheSlope` | the control: the same walk with `collision_test` 0 puts the eye under the ramp |

The slope tests measure only once the brawler stands SUPPORTED near its spawn. Since task 76d a client adds its own
brawler only once it holds an authority state for it, and starts it at that state's position (`OgbWorld-rationale.md`
§13). The authority spawns the brawler above its rest height, so the client's brawler is still dropping when it appears.

**Seen failing:** with the sweep forced off inside `step`, the third test fails: no view collided, and the eye ended
3.54 m under the ramp.
