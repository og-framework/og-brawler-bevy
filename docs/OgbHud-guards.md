<!-- SPDX-License-Identifier: BUSL-1.1 -->
# The HUD header's guards

Prohibitions for `cpp/capi/OgbHud.h`, the C ABI's HUD draw list. Each has a tag at its site. Ids are never reused.

## G-01 — the host's measured size goes into og-brawler's layout unchanged

- **Site:** `cpp/capi/OgbHud.h`, `HostMeasure::size`.
- **Prohibition:** do not round, snap, pad or scale the width and height the host's `ogb_text_measure` returns, and do not
  substitute a size of this library's own for a finite, non-negative one.
- **Consequence:** og-brawler's builders place right-aligned scores, centred banners and the controls HUD's panel edge from
  the measured width. A size that differs by one pixel moves those commands, so the list differs from the one the host's
  own fonts call for, and the pinned hashes of og-brawler-tests' scripted states stop matching for a host that measures
  exactly as the pins do.
- **Seen failing:** `OgbHud.AHostMeasureOffByOnePixelChangesEveryPinnedHash` and bevy_og_brawler's
  `a_host_measure_off_by_one_pixel_misses_every_pinned_hash` show a +1 px width changes every scripted state's hash. The
  golden, `the_bevy_huds_list_for_the_scripted_states_equals_og_brawler_tests_pinned_hashes`, was run with its measure
  poisoned +1 px and failed on its first state (`OgbHud-rationale.md` §4).
- **What breaks if it moves:** the size must be read after the host's call and before og-brawler's builder uses it; a
  check placed after the builder lets a bad size into the layout of the commands already built.

## G-02 — a refused measure publishes no list

- **Site:** `cpp/capi/OgbHud.h`, `PublishedHud::build`, the `refused` branch.
- **Prohibition:** do not publish the list of a build in which the host's measure returned a non-finite or negative size,
  and do not publish the commands built before the bad size.
- **Consequence:** `HostMeasure::size` answers a refused size with zero so the builder can finish. Published, that list
  draws text over its own backdrop and banners at the canvas edge, and its hash names a layout no host asked for.
  `ogb_hud_build` and `ogb_peer_hud` return `OGB_INVALID_ARGUMENT` with an empty view instead, and the Rust binding turns a
  measure that panics into the same refusal.
- **Seen failing:** `OgbHud.ARefusedStateOrMeasureLeavesAnEmptyList` (a NaN width and a −1 width) and og-brawler's
  `a_panicking_measure_refuses_the_build`. `OgbHud.APeersHudListsItsBrawlersTheControlsTheHintAndTheCapNotice` checks
  the same refusal on the `ogb_peer_hud` path with a NaN width.
- **What breaks if it moves:** the check reads `HostMeasure::refused` after `appendMatchHud` has returned; the view is
  written by `writeView` from the cleared list, so a caller that ignores the status still reads an empty list.
