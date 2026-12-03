<!-- SPDX-License-Identifier: BUSL-1.1 -->
# `OgbCamera.h` — guards

For `cpp/capi/OgbCamera.h` (og-brawler-bevy task 57). The why of the file is in `OgbCamera-rationale.md`. Each entry has
a tag at its site. Ids are never reused.

## G-01 — the sweep shortens only a settled Solo arm

- **Site:** `cpp/capi/OgbCamera.h`, `ogbCamera::Camera::step`, the test of `collisionTest`, `blending` and the boom length
  before the sweep. The early return above it ends the step for a Shared view.
- **Prohibition:** do not sweep a Shared view, a view that is blending, or a boom of 0, and do not move the sweep before
  the director's step.
- **Consequence:** the shared camera has no arm; a sweep from the first brawler's root to it would pull the group's view
  in to that brawler whenever something stands between them, which Unreal's shared camera never does. A blended view's
  eye is not on the solo arm, so sweeping it would shorten a line Unreal never tests; Unreal's spring arm shortens the
  solo camera's own arm, and the blend mixes view points already placed (`OgbCamera-rationale.md` §4).
- **Seen holding:** `OgbCamera.TheSweepShortensASettledSoloArmAndNeverTouchesTheSharedCamera` counts one sweep over a
  Solo frame, 40 Shared frames and the blending Solo frame after them.
- **What breaks if it moves:** `boomLengthMetres` is the director's arm times the hit fraction, so the boom the ABI
  reports and the eye agree only while the sweep follows the director's step.
