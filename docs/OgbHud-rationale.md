<!-- SPDX-License-Identifier: BUSL-1.1 -->
# The HUD draw list: `ogb_hud_*` and `cpp/capi/OgbHud.h` (task 37b)

og-brawler builds its screen-space HUD as a draw list (`OGBrawler/Presentation/HudDrawList.h`, task 37a): rectangles,
lines and text runs, laid out with a host's text measure. Unreal's HUD draws that list with its canvas. This ABI returns
the same list to a host that is not Unreal; bevy_og_brawler paints it with egui (`BevyOgBrawler-rationale.md` §14).
og-brawler-bevy transcribes no layout: every position, colour and string is og-brawler's. Guards: `OgbHud-guards.md`;
the live gather's guards are `OgbCapi-guards.md` G-24 and G-25.

## 1. The ABI (additive, version 0)

- **The measure.** `ogb_text_measure { void* ctx; void (*measure)(void* ctx, const char* text, uint32_t len,
  uint32_t font, float scale, float out[2]); }`, 16 bytes. og-brawler's `TextMeasure` concept asks for the size of a run
  of text in a font at a scale; `HostMeasure` satisfies the concept (a `static_assert`) by calling the host. `text` is
  not NUL-terminated: `len` bytes, UTF-8. `out` is the width and height in canvas pixels. The host is called on the
  calling thread, during the call that builds, any number of times.
- **The elements.** `ogb_hud_color` (4 linear floats, 16 bytes), `ogb_hud_command` (8: a `uint8_t` kind, 3 zero bytes,
  an index), `ogb_hud_rect` (32), `ogb_hud_line` (36) and `ogb_hud_text` (40). They are og-brawler's
  `hudDrawList::HudColor`, `HudCommand`, `HudRect`, `HudLine` and `HudText` field for field; `OgbHud.h` asserts the
  sizes and offsets against og-brawler's types, and `og_brawler.h` asserts the sizes and alignments for C and C++. The
  kinds `OGB_HUD_COMMAND_RECT`, `LINE` and `TEXT` are 1, 2 and 3, og-brawler's values, asserted value for value.
  `OGB_HUD_SMALL_FONT` is og-brawler's one font, 0.
- **The view.** `ogb_hud_list` (80 bytes, prefixed) receives pointers to the commands, the four element arrays and the
  text bytes, their counts, the number of measure calls, and og-brawler's `hashOf` of the list. The view stays valid
  until the next build into the same owner.
- **A scripted build.** `ogb_hud_create` / `ogb_hud_destroy` own an `ogb_hud`. `ogb_hud_build(hud, state, measure,
  list)` builds `ogb_match_hud` (88 bytes, prefixed) with og-brawler's `appendMatchHud`: the scoreboard rows
  (`ogb_hud_row`, 28 bytes, with `row_element_size`), the controls HUD's scheme, camera mode and three flags, the
  notice and the hint as byte ranges, and the five scales. `ogb_match_hud_init` fills og-brawler's defaults
  (aim-relative, solo, the default scales and alphas). An `ogb_hud` holds no peer and needs no frame thread; it is how
  a host checks its own measure against og-brawler-tests' pinned hashes (§4).
- **A peer's build.** `ogb_peer_hud(peer, settings, measure, list)` gathers the peer's own state (§2) and builds it into
  a list the peer owns. `ogb_hud_settings` (40 bytes, prefixed) says which parts to draw, the canvas and the five
  scales; `ogb_hud_settings_init` sets the scoreboard, the controls HUD, the notice and the hint on, the legend closed,
  and og-brawler's default scales. It is a frame-thread call, like every `ogb_peer_*` call.
- **The strings.** `ogb_hud_string` returns og-brawler's local-player-limit notice, its session-full notice and its
  co-op hint, so a host's scripted states use og-brawler's bytes.
- **Refusals.** An unknown flag, a non-finite or negative canvas, an unknown scheme or camera mode for the controls
  HUD, rows without the scoreboard flag, a wrong row size, a row with a non-zero reserved byte, an `is_dead` above 1 or
  a non-finite swatch, and a notice or hint pointer that disagrees with its flag return `OGB_INVALID_ARGUMENT` and an
  empty view. So does a measure that returns a non-finite or negative size (`OgbHud-guards.md` G-02). The scales are
  clamped as Unreal reads its console variables (og-brawler's `clampScoreboardScale` and its siblings), not refused.

## 2. The live gather

`ogb_peer_hud` reads what Unreal's HUD reads, from the C API's own state, under the peer's scope:

- **Scoreboard rows:** one row per brawler with an applied pose in the render sink. The swatch is the brawler's tint
  (`vizPalette::kBrawlerPalette` at `tintIndexFor`), which is the colour its mesh wears. The dead flag and the respawn
  countdown come from the brawler's display viz state (`brawlerRingout::State`) against the display snapshot's
  prediction tick, with og-brawler's `scoreboardTicksUntilRespawn`; the rows are ordered by
  `orderedScoreboardRows`. **The score is 0 on every row** (`OgbCapi-guards.md` G-24): Unreal's score arrives by actor
  replication from the authority's `brawlerRingout::ScoreSystem`, which is authority-only, and no channel of this
  library carries it to a client.
- **The controls HUD** draws only on a started client whose own brawler has an applied pose (G-25); Unreal's draws
  nothing while it has no brawler. The scheme is `dAttackMachineSimulation::g_movementScheme`, the view is Shared while
  the client's camera is the shared camera (`ogb_peer_camera`'s last mode) and Solo otherwise, camera look is the
  primary player's held block-look, the legend comes from the settings, and the legacy stick swap is
  `g_swapMoveAndAimSticks`.
- **The notice** is the client's local-player notice (`brawlerLocalPlayers`' `notice`), the cap notice or the
  session-full notice, for as long as og-brawler shows it.
- **The co-op hint** draws on a client while its own brawler is presented and at most one local player is live. Unreal
  shows the same text on its join screen only; og-brawler's `MatchHud` carries it for a match, and its scripted states
  use it in the one-player state. The stand-in turns it on only when it reads devices (`Standin-rationale.md`).

The authority builds a list too: the scoreboard of its brawlers, with no controls HUD, notice or hint. Before the peer
starts, the list is empty and the status is `OGB_OK`.

## 3. What is not drawn

- **The input history** (Unreal's frame meter and input-history panel) has no builder in `HudDrawList.h`, so there is
  nothing for this ABI to return. Its switch stays off in Bevy, which is its default.
- **Scores** stay 0 on a client until a score path exists (§2).

## 4. The golden and its seen-failing case

og-brawler-tests pins the list hash and command count of five scripted states (`HudDrawListTest.cpp`'s
`kPinnedStates`), built with a fixed-advance measure: 7 px per byte times the scale wide, 13 px times the scale high.
Two tests rebuild the same states through this ABI with the same measure:

- `OgbHud.TheScriptedStatesThroughTheAbiEqualOgBrawlerTestsPinnedHashes` (C++, `[ogb]`), against a copy of the pinned
  table and against og-brawler's own `appendMatchHud` called directly. The copy is `OgbHudTest.cpp`'s `kPinnedStates`:
  the names, command counts and list hashes of og-brawler-tests' `Source/OGBrawlerTests/HudDrawListTest.cpp`
  `kPinnedStates`, in its order.
- bevy_og_brawler's `the_bevy_huds_list_for_the_scripted_states_equals_og_brawler_tests_pinned_hashes` (Rust), through
  the Rust binding's `Hud::build` and its measure trampoline, the path the Bevy HUD's own builds take. It reads the
  pinned table from the pinned `extern/og-brawler-tests` file at test time, so a pin move that changes the table changes
  the test's expectation with it, and it recomputes the hash in Rust over the returned view.

The pinned measure hash also hashes the list's command count at each measure call. A host's measure cannot see that
count through the ABI, so the goldens pin the list hash, the command count and the measure-call count, not the measure
hash.

**Seen failing:** with the Rust golden's measure poisoned to return one pixel more width, the golden fails on its first
state (task 37b's impl notes hold the run). Kept as tests: `OgbHud.AHostMeasureOffByOnePixelChangesEveryPinnedHash` and
`a_host_measure_off_by_one_pixel_misses_every_pinned_hash` show that +1 px changes every state's list hash while the
command counts stay equal.

## 5. The tests

`cpp/capi/tests/OgbHudTest.cpp`, `[ogb]`:

- the five pinned states through `ogb_hud_build`, and the same five with a +1 px measure;
- the view field for field and bit for bit against og-brawler's list, with zeroed reserved bytes;
- `ogb_hud_string` against og-brawler's texts;
- every refusal of §1, each leaving an empty view;
- the defaults, and an out-of-range scale clamped to the maximum's list;
- a live session: a client's list with one row, the hint and no notice; with a second local player, two rows and no
  hint; once four local players are requested and one more join is refused (`OGB_LOCAL_PLAYER_LIMIT`), the cap notice;
  on the one-player client, a NaN measure through `ogb_peer_hud` is refused (`OGB_INVALID_ARGUMENT`, no commands, after
  the measure was called) and the next build lists the same commands again (`OgbHud-guards.md` G-02);
- `ogb_peer_hud`'s refusals: an unknown flag, a negative canvas, a short struct, no measure, and another thread.
