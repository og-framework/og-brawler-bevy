<!-- SPDX-License-Identifier: BUSL-1.1 -->
# bevy_og_brawler's guards

<!-- lint-external-ref: AssetMut -- Bevy 0.19.1's mutable asset guard (bevy_asset), not a name of this tree -->
<!-- lint-external-ref: TakeHighestAbsoluteValue -- Unreal Engine's Enhanced Input accumulation behaviour, not a name of this tree -->
<!-- lint-external-ref: InputAction.h -- Unreal Engine's Enhanced Input header, not a file of this tree -->
<!-- lint-external-ref: Window::set_cursor_position -- a method of Bevy 0.19.1's Window (bevy_window), not a name of this tree -->
<!-- lint-external-ref: changed_windows -- a system of Bevy 0.19.1's bevy_winit, not a name of this tree -->

Prohibitions for `crates/bevy_og_brawler/src/lib.rs`, `crates/bevy_og_brawler/src/render.rs` and
`crates/bevy_og_brawler/src/controls.rs`. Each has a tag at its
site. Ids are never reused.

## G-01 — an entity's tags are its spawn's

- **Site:** `crates/bevy_og_brawler/src/lib.rs`, `sync_brawlers`, the branch for a brawler that already has an entity.
- **Prohibition:** do not change an entity's `Brawler` fields, or add or remove its `LocalBrawler`, from a later
  `ogb_peer_brawlers` listing. The tags are the listing at the spawn, until the despawn.
- **Consequence:** the C ABI takes a client's `local_index` and `is_local` from its map of the roster's local entries,
  which can drop a leaving local brawler one frame before og-sim-host unregisters it (`BevyOgBrawler-rationale.md` §9).
  A tag that followed the listing would turn that brawler remote for a frame before its despawn: a system keyed on
  `LocalBrawler` sees it removed and the entity still alive, and a camera that frames the local brawlers (task 57) loses
  one a frame early.
- **Seen failing:** with the branch retagging from the listing, `an_entity_keeps_the_tags_of_its_spawn_while_the_listing_flickers_until_its_despawn`
  fails (task 55's retag mutant).
- **What breaks if it moves:** the spawn's tags are right because a brawler's first listing already carries its index:
  the C ABI's client frame lists the roster's local entries before it asks the host to register new ones
  (`cpp/capi/OgbCapi.cpp`, `serviceClientFrame`: `listLocalPlayers`, then `adoptRoster`). If registration moved before
  that listing, a local brawler could be listed remote at its spawn and keep that tag for its life. The scenario's
  `own-local` and `coop-add` checks would then fail.

## G-02 — a brawler moves by its `Transform`, never by its mesh

- **Site:** `crates/bevy_og_brawler/src/render.rs`, `place_brawlers`, the write of the pose frame's root and facing into
  the brawler's `Transform`.
- **Prohibition:** do not write the body mesh (`Assets<Mesh>::get_mut` and a write through it), a per-brawler mesh or a
  material from a per-frame system. Pose and facing go into the `Transform` only; the tint is chosen once, when the
  brawler is dressed.
- **Consequence:** every brawler shares the one body mesh made at startup. A write through `get_mut` marks it modified,
  and Bevy uploads the whole mesh to the GPU again in that frame, for every frame; a per-brawler copy multiplies the
  meshes by the brawlers. Task 16's acceptance is zero mesh writes per frame.
- **Seen failing:** with `place_brawlers` rewriting the body mesh's normals each frame (task 16's mutant),
  `brawlers_move_every_frame_and_the_body_mesh_is_written_once` fails with `61 mesh writes`. A `get_mut` that is
  never written through sends no `Modified` (Bevy 0.19's `AssetMut` sends it on a mutable dereference), so that first form
  of the mutant passed, and is not a control.
- **What breaks if it moves:** the body mesh's origin is the model's, `root_to_model` below the root, so the translation
  is the root plus `root_to_model`; the rotation is the pose frame's facing.

## G-03 — the keys and the D-pad combine by the larger absolute value

- **Site:** `crates/bevy_og_brawler/src/controls.rs`, `highest_absolute`, in `DeviceFrame::controls_of`.
- **Prohibition:** do not add, clamp or prefer one source of the move keys over the other.
- **Consequence:** Unreal's Move action maps WASD and the D-pad together, and Enhanced Input's default accumulation is
  `TakeHighestAbsoluteValue` (`InputAction.h`). A sum would give 2 for W with D-pad up, outside the unit range the
  routing expects; a preference would drop the other device's opposite input.
- **Seen failing:** with the two sources summed, `the_keyboard_and_mouse_drive_index_zero_and_gamepad_i_drives_index_i`
  fails on index 0's y (W and D-pad up give 2); with the keys preferred, it fails on x (no key, D-pad left).
- **What breaks if it moves:** nothing.

## G-04 — the cursor comes from `CursorMoved`, never by writing the window's cursor

- **Site:** `crates/bevy_og_brawler/src/controls.rs`, `read_devices`, the `CursorMoved` and `CursorLeft` reads.
- **Prohibition:** do not set `Window::set_cursor_position` (or the physical form) to feed or reset the cursor, in the
  plugin or in a host's synthetic input.
- **Consequence:** bevy_winit copies a changed window cursor position to the OS, which moves the user's real mouse
  pointer. The plugin reads the last `CursorMoved` message instead, which winit writes for a real mouse and a test or a
  synthetic driver can write without touching the OS.
- **Seen failing:** not run as a mutant; the consequence is bevy_winit's `changed_windows`, read in its source.
- **What breaks if it moves:** a cursor that never moves after the app starts has no position until its first
  `CursorMoved`, so the mouse aim is zero until then.

## G-05 — gamepad k is the k-th to connect, not the k-th entity

- **Site:** `crates/bevy_og_brawler/src/controls.rs`, `read_devices`, the `DeviceFrame` whose gamepads come from
  `GamepadConnectionOrder::ordered`.
- **Prohibition:** do not order the gamepads by their `Entity`, or by the query's iteration order, or drop the
  `GamepadConnectionEvent` read that feeds the order.
- **Consequence:** gamepad k drives local index k, so a wrong order hands one player's pad to another. Bevy reuses a
  freed entity's index and reserves entities in no order a connection follows: a pad that connects second can hold the
  lower entity and take index 0.
- **Seen failing:** with the gamepads sorted by `Entity` (task 17b's rule), the stand-in's
  `the_scripts_pads_connect_in_order_and_pad_k_reaches_index_k_only_while_it_is_live` fails: index 0's left stick reads
  pad 1's (0, 0) instead of pad 0's (0.5, −0.25).
- **What breaks if it moves:** a pad never seen connecting (one connected before the plugin) follows the ordered ones,
  by entity; a disconnect moves the later pads up one index.

## G-06 — a player that leaves `Live` has its scripted input cleared

- **Site:** `crates/bevy_og_brawler/src/lib.rs`, `drive_peer`, the `clear_departed` call after `drive`.
- **Prohibition:** do not remove the call, and do not move it before `drive`, whose `local_players` read it compares
  against the indices that were `Live` before the frame.
- **Consequence:** `drive` posts every `Some` entry of `LocalScriptedInputs` while the session runs. Without the clear,
  a player that joins again at a departed index is driven, from its first `Live` frame, by the input the previous player
  last had: the re-join starts on stale input. The C ABI clears its own copy (`OgbCapi-rationale.md` §11).
- **Seen failing:** not run as a mutant of the call; the unit test
  `a_player_that_leaves_live_has_its_scripted_input_cleared_and_the_others_keep_theirs` checks `clear_departed`.
- **What breaks if it moves:** a host that writes an index's input every frame writes it again after the clear; the
  clear removes only what nobody posts again.

## G-07 — a started peer's events are polled once more after it stops

- **Site:** `crates/bevy_og_brawler/src/lib.rs`, `stop_on_exit`, the `take_events` call after `stop`.
- **Prohibition:** do not drop this poll, and do not move it before `peer.stop()`.
- **Consequence:** `ogb_peer_stop` applies the step thread's last observations to the event queue (`OgbEvents-rationale.md`
  §2). They are queued after the last `ogb_peer_frame`, so without this poll the events of a session's last frame are
  never logged as `[OgBevy.Event]` nor written as `BrawlerEvent`; before `stop` they are not queued yet.
- **Seen failing:** not run as a mutant; no scenario has a transition in its last frame.
- **What breaks if it moves:** the poll is skipped for a peer that never started: only a started peer's frame and stop
  queue events.
