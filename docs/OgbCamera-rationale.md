<!-- SPDX-License-Identifier: BUSL-1.1 -->
# The client's camera: `OgbCamera.h` and its tests

For `cpp/capi/OgbCamera.h`, `cpp/capi/tests/OgbCameraTest.cpp` and `cpp/capi/tests/OgbCameraCoopTest.cpp` (og-brawler-bevy
tasks 16 and 57). Since task 57 the camera is og-brawler's camera director, `brawlerCameraDirector::Director<GlmCameraMath>`
(`OGBrawler/Presentation/BrawlerCameraDirector.h`), which Unreal's camera controller also runs: Solo is the orbit camera of
one local brawler, and Shared frames every listed local brawler. `OgbCamera.h` adds only what Unreal's spring arm adds
after the director: the sweep (§4). The eye's arithmetic is og-brawler's `OGBrawler/Presentation/OrbitCameraView.h`
(§2); task 16's copy of it in `cpp/capi` is deleted (task 57). The C ABI that runs the camera, `ogb_peer_camera`, is in
`OgbCapi-rationale.md` §12; the Bevy side is in `BevyOgBrawler-rationale.md` §11. The prohibition is in
`OgbCamera-guards.md`.

<!-- lint-external-ref: USpringArmComponent -- Unreal Engine's spring arm component, not a file of this tree -->
<!-- lint-external-ref: AspectRatio_MaintainXFOV -- Unreal Engine's aspect-ratio constraint value, not a name of this tree -->
<!-- lint-external-ref: ECC_Camera -- Unreal Engine's camera collision channel, not a name of this tree -->
<!-- lint-external-ref: FRotationMatrix -- Unreal Engine's rotation matrix type, not a name of this tree -->
<!-- lint-external-ref: bDoCollisionTest -- a property of Unreal Engine's USpringArmComponent, not a name of this tree -->
<!-- lint-external-ref: ProbeSize -- a property of Unreal Engine's USpringArmComponent, not a name of this tree -->
<!-- lint-external-ref: PerspectiveProjection::fov -- a field of Bevy's perspective projection (bevy_camera) -->

## 1. The director, frame by frame

`ogbCamera::Camera::step(settings, deltaSeconds, aspect, brawlers, sweep)` builds the director's `FrameInput` and calls
`Director::step` once:

| Input | From |
|---|---|
| `deltaSeconds` | the period `ogb_peer_frame` was last given: the camera steps once per peer frame (`OgbCapi-guards.md` G-14) |
| `aspect` | the viewport's, as the host passes it |
| one `LocalBrawler` per listed local brawler, in local-index order | `key` the sim id; `position` and `boomPivot` the pose frame's root; `controls` the player's look, aim stick and block-look (`OgbControls-rationale.md` §4), zero for a player no host drives by controls; `ground` the pose frame's guard up in Unreal's axes (`ueDirectionOfSim`) and its SUPPORTED flag |

Which brawlers are listed is the ABI's (`OgbCapi-rationale.md` §12, G-22): index 0's own brawler and each Live local
player's, each only once it has an applied pose and a pose frame. A Requested player is never listed.

What the director does with them (og-brawler's `BrawlerCameraDirector-rationale.md` has the full account):

- **The mode** is `viewFor(count)`: no view with none, Solo with one, Shared with two or more. So the camera turns
  Shared on the first frame a second local brawler is listed, and Solo on the first frame only one is.
- **The rigs.** Each listed brawler has an orbit rig, keyed by its sim id, seeded at the iso rotation the frame it is
  first listed and erased the frame it is not. Every rig integrates every frame, Shared or not.
- **The re-seed.** Turning from a Shared view to a Solo one re-seeds that brawler's rig at the iso rotation
  (`reseedsSoloCamera`); `View::reseeded` is true on that frame.
- **The shared camera** is made the first time the mode is Shared, at the iso rotation, and follows the group with
  `frameGroup` (the iso framing and follow settings).
- **The blend.** A change of target blends the old view point into the new one over `viewBlendSeconds` (0.25 s);
  `View::blending` is true while it does.

`Settings::director` is og-brawler's `brawlerCameraDirector::Settings`: the iso rotation (pitch −60°, yaw 0°), the
orbit camera's settings (a 2500 cm boom at the target pitch, a 40° fov on the shorter axis), the mouse-x inversion, the
iso framing and follow, and the blend time. The ABI sets the first three (`ogb_camera_settings`); the rest keep
og-brawler's defaults.

The output in the simulation frame, metres: the eye, its rotation (Bevy's camera looks along its local −z), the
horizontal and vertical fov, the boom length (0 for the shared camera), and the flags. `Camera` adds the forward, the
view pitch and yaw read back from that forward in Unreal's axes, and, for a Solo view, the pivot and the sim id.

## 2. From the boom to the eye: og-brawler's `OrbitCameraView.h`

Unreal's spring arm puts the camera at its end, looking along the arm's rotation: eye = pivot − forward × arm length,
and the camera's axes are the rotator's. The director does the same in Unreal's centimetres and turns the result into
the sim frame with `OrbitCameraView.h`:

- `ueRotatorAxes(pitch, yaw)` is `FRotationMatrix` of a rotator with roll 0: x = (cos p cos y, cos p sin y, sin p),
  y = (−sin y, cos y, 0), z = (−cos y sin p, −sin y sin p, cos p).
- `simDirectionOfUe` maps Unreal's x, y, z (forward, right, up) to `simFrame::kForward`, `kRight` and `kUp`;
  `ueDirectionOfSim` is its inverse, dot products with the same three axes.
- Unreal's centimetres become metres through `simFrame::kUeCentimetresPerUnit` (100).
- `eyePose` gives the rotation as the basis (right, up, −forward).

`OgbCamera.TheEyeIsUnrealsSpringArmEndAtFourCorners` checks `eyePose` against a hand-written spring arm in Unreal's axes
at four rotations and boom lengths, mapped to the sim frame only at the end.

## 3. The field of view

Unreal's camera keeps its horizontal angle (`AspectRatio_MaintainXFOV`), and the director gives that angle for the
viewport's aspect. Bevy's `PerspectiveProjection::fov` is the vertical angle, so the view carries both: the vertical one
in radians, 2·atan(tan(h/2) / aspect). At 16:9 with the defaults and the iso pitch, the horizontal angle is
2·atan(tan 20° × 16/9) = 65.810°, and the vertical one 40.000°.

## 4. Camera collision

Unreal's spring arm tests collision by default (`USpringArmComponent`: `bDoCollisionTest` true, `ProbeSize` 12 cm, channel
`ECC_Camera`, no lag), and og-brawler-unreal overrides none of these. `Camera::step` sweeps a sphere of
`probeRadiusMetres` (0.12 m, `kSpringArmProbeRadiusMetres`) from the pivot to the director's eye. On a hit at fraction f
the eye is pivot + (eye − pivot) × f, the boom length is multiplied by f, and the view is marked collided;
`desiredEye` keeps the unswept eye. The sweep itself is the caller's: a function of (from, delta) that returns the hit
fraction, so `Camera` has no physics dependency and the tests can count or disable it.

Only a settled Solo view is swept: not the shared camera, which has no arm, not a view that is blending, and not a boom
of 0 (`OgbCamera-guards.md` G-01). Unreal's spring arm is on the brawler's character, so it shortens only the solo
camera's arm; while the view blends, Unreal shows a blend of the two cameras' views, each already placed.

The ABI's sweep runs on the frame thread against the client's viz world (`OgbCapi-rationale.md` §12). The pivot is the
pose frame's root, the capsule centre, which is where Unreal's spring arm is attached (the character's root component).

## 5. Tests

| Test | What it shows |
|---|---|
| `OgbCamera.TheEyeIsUnrealsSpringArmEndAtFourCorners` | §2 |
| `OgbCamera.TheDirectorSeedsAtTheIsoRotationAndGivesTheVerticalFovOfUnrealsHorizontalOne` | with no brawler, no view; with one, a Solo view of that brawler seeded at view pitch 60°, yaw 0°, boom 25 m, horizontal fov 65.810° at 16:9 (`fovAtPitch` then `horizontalFovDeg`), and a vertical fov that turns back into it within 0.01°; one sweep |
| `OgbCamera.TheSweepShortensASettledSoloArmAndNeverTouchesTheSharedCamera` | a sweep that hits halfway shortens the Solo arm to 12.5 m and keeps the 25 m desired eye; 40 Shared frames and the re-seeded, blending Solo frame after them are not swept |
| `OgbCamera.WalkingUpASlopeWithTheBoomBehindTheBrawlerTheEyeNeverEndsInsideTheTerrain` | a client brawler walks up a 20° ramp with the camera behind it (iso yaw −90°, aim −x, `slope_yaw_deg_per_sec` 0): the unswept eye goes more than 1 m under the ramp, the swept eye never goes under it |
| `OgbCamera.WithTheSweepOffTheSameWalkPutsTheEyeUnderTheSlope` | the control: the same walk with `collision_test` 0 puts the eye under the ramp |
| `OgbCamera.AJoinGivesSharedOnTheFrameOfTheJoinersFirstPoseAndTheLeaveReseedsSoloAtTheIsoAngle` | over UDP, a client joins local player 1 and leaves it: `ogb_peer_camera` turns Shared on the first frame the joiner is Live and presented, and Solo on the first frame it is not, with `OGB_CAMERA_RESEEDED` (once in the run), `OGB_CAMERA_BLENDING`, pitch 60°, yaw 0°, boom 25 m; while Shared, index 1's staged camera forward is the previous frame's view forward |
| `OgbCamera.ARefusedJoinNeverLeavesSolo` | the same run against a server that seats one local player per connection: the join is refused with `IndexOutOfRange`, and the camera stays Solo, never re-seeded |

The slope tests measure only once the brawler stands SUPPORTED near its spawn. Since task 76d a client adds its own
brawler only once it holds an authority state for it, and starts it at that state's position (`OgbWorld-rationale.md`
§13). The authority spawns the brawler above its rest height, so the client's brawler is still dropping when it appears.

**Seen failing:** with the sweep forced off inside `step`, the third test fails: no view collided, and the eye ended
3.54 m under the ramp (task 16).
