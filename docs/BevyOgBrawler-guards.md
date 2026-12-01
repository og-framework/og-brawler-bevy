<!-- SPDX-License-Identifier: BUSL-1.1 -->
# bevy_og_brawler's guards

Prohibitions for `crates/bevy_og_brawler/src/lib.rs`. Each has a tag at its site. Ids are never reused.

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
