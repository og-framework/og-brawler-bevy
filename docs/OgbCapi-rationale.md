<!-- SPDX-License-Identifier: BUSL-1.1 -->
# The C ABI, version 0: `og_brawler.h`, `og_brawler_capi` and its C++ tests

For `include/og_brawler.h`, `cpp/capi/OgbCapi.cpp`, `cpp/capi/BrawlerBevyTraits.h`, `cpp/tests/OgbCapiTest.cpp` and the
files in `cpp/capi/tests/`. The prohibitions are in `OgbCapi-guards.md`.

<!-- lint-external-ref: stdint.h -- the C standard library header, not a file of this tree -->
<!-- lint-external-ref: spawn_07 -- a placement name made at run time by the "spawn_%02u" snprintf in cpp/capi/OgbCapi.cpp, so no code spells it -->
<!-- lint-external-ref: ogb_capi_tests -- a CMake target, the add_executable in cpp/CMakeLists.txt; the lint does not index CMake files -->
<!-- lint-external-ref: updateGameThreadCache -- a method of og-brawler-unreal's Source/OGBrawlerUnreal/OGBrawlerInputCollectionComponent.cpp, outside this tree -->
<!-- lint-external-ref: host_match -- the scenario name run.py takes, and the module tools/scenario/host_match.py; the lint does not index .py files -->

## 1. What version 0 is

Task 4 fixes the version 0 surface. `OGB_ABI_VERSION` stays 0, and a `static_assert` in `OgbCapi.cpp` keeps it there.
Later phases extend version 0; they do not break it:
- **Every struct holds fixed-width fields only.** The header asserts each struct's size and alignment, for C (`_Static_assert`,
  `_Alignof`) and for C++ (`static_assert`, `alignof`), so a compiler that lays one out differently fails to compile.
  Explicit `reserved` fields fill the padding, so bindgen and a C compiler see the same bytes.
- **A single struct the caller passes in, or asks the library to fill, starts with `struct_size` and `abi_version`.**
  Version 0 requires `struct_size == sizeof` of its version 0 layout (`OGB_BAD_SIZE` otherwise) and `abi_version == 0`
  (`OGB_BAD_VERSION`). A later version appends fields and accepts the shorter version 0 size.
- **An array the library fills carries no prefix in its elements; the call carries their size instead.**
  `ogb_peer_brawlers`, `ogb_peer_poses` and `ogb_peer_local_players` take `uint32_t element_size` as their third
  parameter, right after the output array, and return `OGB_BAD_SIZE` unless it equals version 0's `sizeof` of the element
  (`ogb_brawler` 8, `ogb_pose` 64, `ogb_local_player` 16). The caller passes the `sizeof` it was compiled with, which is its
  array's stride. A later library that appends fields to an element accepts every older element size and writes that
  version's elements at that stride, so a version 0 caller's array is never overrun.
- **`ogb_counters` grew inside version 0** (task 54): five local-player counters and `reserved1` were appended after
  `reserved0`, so it is 80 bytes. `ogb_peer_counters` accepts both sizes. With `struct_size` 80 it fills every field. With
  56, the B1 gate's layout, it fills only those 56 bytes and writes 56 into `struct_size`. A `static_assert` pins the
  first appended field at byte 56 (`kCountersBeforeLocalPlayersBytes`). Any other size is `OGB_BAD_SIZE`.
- **It grew again with task 11**: six terrain counters after `reserved1`, so it is 104 bytes, and 80 is accepted too
  (`kCountersBeforeTerrainBytes`). Task 11 also filled the reserved `ogb_world_wanted` and `ogb_world_offer`, and added
  the world manifest, its functions and `ogb_world_released`, all appended (`OgbWorld-rationale.md` §2).
- **And with task 13**: `anchor_range_crossings` and `reserved2` after `offers_refused`, so it is 112 bytes, and 104 is
  accepted too (`kCountersBeforeAnchorBytes`). The manifest's `reserved0` became `anchor_range_metres`, same bytes, whose 0
  means the default (`OgbWorld-rationale.md` §12).
- **The handle is opaque** (`ogb_peer`), and every function returns an `ogb_status` (`int32_t`), except the three
  process-wide ones that cannot fail (`ogb_abi_version`, `ogb_backend_token`, `ogb_set_log_sink`).
- The header is plain C (`stdint.h`, `extern "C"`), so it serves Rust today and any later caller (Godot GDExtension, C#).

## 2. The statuses

| Status | When |
|---|---|
| `OGB_OK` (0) | done |
| `OGB_INVALID_ARGUMENT` | a null pointer where one is needed, a null output array with a capacity above 0, a value out of range or not finite (a co-op config field included, §5), a reserved field that is not 0, a local-player op that is neither join nor leave |
| `OGB_BAD_SIZE`, `OGB_BAD_VERSION` | a struct's `struct_size` or `abi_version` is not version 0's; a list's `element_size` is not its element's version 0 `sizeof` (`OGB_BAD_SIZE`) |
| `OGB_WRONG_THREAD` | a peer function called on a thread other than the peer's frame thread (§4) |
| `OGB_BAD_STATE` | a call out of the lifecycle's order (§4) |
| `OGB_ALREADY_STARTED` | a second `ogb_peer_start_session` on one peer, also after a stop (G-04) |
| `OGB_NOT_READY` | a client has no roster entry of its own yet: `ogb_peer_start_session` and `ogb_peer_set_scripted_input` wait for it; frame and retry. A client the server refused never gets one and returns `OGB_NOT_READY` forever: read `link_state` and `disconnect_reason` (`ogb_peer_info_get`) to tell a refusal from a wait |
| `OGB_WRONG_ROLE` | input on the authority (G-05), or a client-only call on the authority |
| `OGB_OPEN_FAILED` | `ogb_peer_open`: og-net's endpoint did not start (the socket could not be bound) |
| `OGB_NOT_IMPLEMENTED` | a reserved function (§8) |
| `OGB_LOCAL_PLAYER_LIMIT` | `ogb_peer_local_player_join` on a client whose four local players are all wanted (§11); nothing is sent, the limit notice is shown |
| `OGB_NOT_CONNECTED` | a local-player request while the client's link is not connected, or when the link has no server connection to send it on (§11) |
| `OGB_NO_LOCAL_PLAYER` | `ogb_peer_local_player_leave` when only player 0 is wanted (§11) |
| `OGB_HASH_MISMATCH` | `ogb_peer_world_offer`: the offer's content hash is not the one the C side computes over its samples (`OgbWorld-rationale.md` §2) |
| `OGB_NOT_WANTED` | `ogb_peer_world_offer`: the peer has no world, does not want that chunk, or holds an offer for it already |
| `OGB_BAD_ANCHOR` | the manifest's anchor is not finite integer metres within 2^24 m, or its X or Z is not on the chunk grid from the lattice origin (`OgbWorld-rationale.md` §12) |
| `OGB_WORLD_TOO_DEEP` | the manifest's minimum height lies more than the park snap, 500 m, below the anchor's datum (§12 there) |
| `OGB_BEYOND_ANCHOR_RANGE` | a config spawn point lies farther than the anchor range from the anchor (§12 there) |

A peer created with a world also returns `OGB_NOT_READY` from `ogb_peer_start_session` until its start set of chunks is
offered (`OgbWorld-rationale.md` §4).

## 3. The functions

| Function | Contract | Refuses with |
|---|---|---|
| `ogb_abi_version()` | returns `OGB_ABI_VERSION` (0) | — |
| `ogb_backend_token(out, capacity)` | `jolt:<16 hex digits>`, the token Unreal's build identity prints (`OgbBuild-rationale.md` §3); `snprintf`'s contract: returns the full length, writes at most `capacity - 1` characters and a NUL, `out` may be null when `capacity` is 0; computed once per process | — |
| `ogb_set_log_sink(fn, ctx)` | process-wide, callable from any thread (§7) | — |
| `ogb_peer_config_init(config, role)` | fills version 0's defaults (§5) | `OGB_INVALID_ARGUMENT` (null, a role that is neither `OGB_ROLE_AUTHORITY` nor `OGB_ROLE_CLIENT`) |
| `ogb_peer_config_identity(config, out[32])` | the world identity `ogb_peer_create` would give og-net (§5) | the config checks below; `OGB_INVALID_ARGUMENT` for a null output |
| `ogb_peer_create(config, &peer)` | validates the config, builds the peer; the calling thread becomes its frame thread; `*peer` is null on any refusal | `OGB_INVALID_ARGUMENT`, `OGB_BAD_SIZE`, `OGB_BAD_VERSION` (§5) |
| `ogb_peer_open(peer)` | binds the socket; a client connects | `OGB_BAD_STATE` unless just created; `OGB_OPEN_FAILED` (the peer stays created) |
| `ogb_peer_start_session(peer)` | starts the session; a client adds no brawler here: `adoptRoster` adopts its own like every other (§6) | `OGB_BAD_STATE` before open; `OGB_ALREADY_STARTED`; `OGB_NOT_READY` (client) |
| `ogb_peer_frame(peer, dt)` | one frame (§6) | `OGB_INVALID_ARGUMENT` (dt negative or not finite); `OGB_BAD_STATE` unless opened or started |
| `ogb_peer_stop(peer)` | closes the link and stops the session | `OGB_BAD_STATE` unless opened or started |
| `ogb_peer_destroy(peer)` | stops the peer if it runs, then frees it | `OGB_INVALID_ARGUMENT`, `OGB_WRONG_THREAD` (the peer is then not freed) |
| `ogb_peer_info_get(peer, info)` | role, phase, link state and disconnect reason, the bound port, the own sim id (0 until known) | prefix checks |
| `ogb_peer_counters(peer, counters)` | frames, registered brawlers, registration refusals, connections joined and left (authority: og-net's connection events), the prediction and authority ticks and the clock's stalls, skips and hard resyncs (from the display snapshot, once started), and the local-player counters (§11) | prefix checks; `struct_size` 80 or 56 (§1) |
| `ogb_peer_brawlers(peer, out, element_size, capacity, &count)` | the registered brawlers `{sim_id, local_index, is_local}`; `count` is the total, at most `capacity` are written; on a client, `local_index` is the roster's index for a brawler the roster lists as this client's (0 for its own brawler until the roster is read), `OGB_NO_LOCAL_INDEX` otherwise and always on the authority | `OGB_INVALID_ARGUMENT` (null `count`, null `out` with a capacity); `OGB_BAD_SIZE` (`element_size` is not `sizeof(ogb_brawler)`, §1) |
| `ogb_peer_poses(peer, out, element_size, capacity, &count)` | the presenter's poses `{sim_id, flags, local f32[3], rotation f32[4] (x, y, z, w), world f64[3]}`; `OGB_POSE_APPLIED` once the presenter wrote it, `OGB_POSE_HAS_ROTATION` when it carries one (identity otherwise); `world = anchor + local` | as `ogb_peer_brawlers`; `OGB_BAD_SIZE` unless `element_size` is `sizeof(ogb_pose)` |
| `ogb_peer_anchor(peer, out[3])` | the anchor in f64 metres: the manifest's, 0 for a floor peer (design §14.1; `OgbWorld-rationale.md` §12) | `OGB_INVALID_ARGUMENT` |
| `ogb_peer_set_scripted_input(peer, local_index, input)` | the synced input fields of local player `local_index`'s brawler, posted to its mailbox for the next steps: index 0 is the client's own brawler; an index of 1 to 3 posts to its brawler while it is `OGB_LOCAL_PLAYER_LIVE`, and is otherwise dropped, counted in `local_inputs_dropped` and answered `OGB_OK` | `OGB_INVALID_ARGUMENT` (index 4 or more, a float not finite, an attack byte above 1, `reserved0` not 0), prefix checks, `OGB_WRONG_ROLE` on the authority, `OGB_BAD_STATE` unless opened or started, `OGB_NOT_READY` (index 0 before the own sim id is known) |
| `ogb_peer_set_controls(peer, local_index, controls)` | local player `local_index`'s devices this frame, fed to og-brawler's `BrawlerInputCollection` as Unreal's input component feeds it (§13): index 0 is the client's own brawler; an index of 1 to 3 drives its brawler while it is `OGB_LOCAL_PLAYER_LIVE`, and is otherwise dropped, counted in `local_inputs_dropped` and answered `OGB_OK` | `OGB_INVALID_ARGUMENT` (index 4 or more, an unknown flag, a scheme above 4, a float not finite), prefix checks (the 8-byte prefix is `OGB_NOT_IMPLEMENTED`), `OGB_WRONG_ROLE` on the authority, `OGB_BAD_STATE` unless opened or started, `OGB_NOT_READY` (index 0 before the own sim id is known) |
| `ogb_peer_present`, `ogb_humanoid_model`, `ogb_palette` and the three camera functions | §12 | §12 |
| the six local-player functions | §11 | §11 |
| the world functions (`ogb_peer_create_world`, `ogb_peer_world_wanted`, `ogb_peer_world_offer`, `ogb_peer_world_released`, and the process-wide `ogb_world_manifest_init`, `ogb_world_identity`, `ogb_peer_config_world_identity`, `ogb_world_chunk_hash`) | `OgbWorld-rationale.md` §2 | `OgbWorld-rationale.md` §2 |

Every peer function checks, in this order: the handle (`OGB_INVALID_ARGUMENT` for null), the thread (`OGB_WRONG_THREAD`, G-03),
its pointers, a struct prefix or an element size (`OGB_BAD_SIZE`, `OGB_BAD_VERSION`), its values, the role (`OGB_WRONG_ROLE`), the
phase. A list's output array may be null when its capacity is 0, which asks for the count alone; its element size is
checked all the same.

## 4. The lifecycle and the frame thread

- **Phases:** created → opened (`ogb_peer_open`) → started (`ogb_peer_start_session`) → stopped (`ogb_peer_stop`).
  `ogb_peer_destroy` is allowed in every phase and stops a running peer first. A stopped peer is not restarted: one session
  per peer (std-game design §6), so a new session is a new peer.
- **The frame thread** is the thread that called `ogb_peer_create`. Every peer function, `ogb_peer_stop` and
  `ogb_peer_destroy` included, must be called on it; any other thread gets `OGB_WRONG_THREAD` and changes nothing. The
  Rust `Peer` (task 5) is `!Send + !Sync`, so the compiler enforces this first (design D3).
- **Why:** og-brawler's `BrawlerStdGame` has no lock. Its hooks run on the frame thread, with one exception: an
  authority's `afterSessionConfigured` runs on the runner inside `ogb_peer_start_session`, ordered by the runner's start
  latch (og-sim-host `StdSessionHost-rationale.md` §12). Unreal's roster relies on its game thread the same way.
- **Per-peer logging:** each call enters the peer's `PeerScope`, so every line the call writes, and every thread it starts,
  reaches the peer's log context (og-sim-host `StdPlatform.h`).
- **A client waits for its roster entry.** `ogb_peer_start_session` on a client returns `OGB_NOT_READY` until the server's
  roster names a local entry and the client holds a clock sample. The caller frames and retries. This is the order og-sim-
  session's headless scenario follows, and `StdSessionHost::startSession` checks that og-net's I/O thread runs.
- **`ogb_peer_open` reads `StdSessionHost::open`'s result.** Since og-brawler-bevy task 51b, `open` returns a
  `[[nodiscard]] bool` instead of aborting through an `OG_CHECK` when og-net's endpoint does not start, and logs
  `[Error][SimHost.Open]`. The ABI returns `OGB_OPEN_FAILED` for `false` and the peer stays created. Task 4's scratch-socket
  probe, which bound the same address and port first, was removed with task 54.

## 5. The config and the world identity

`ogb_peer_config` (204 bytes):
- `role`; `bind_address` (IPv4; 0.0.0.0 is any) and `bind_port` (0 asks for an ephemeral port; `ogb_peer_info_get` reports
  the bound one); a client's `server_address` (IPv4) and `server_port`, both required;
- `build_identity_seed` (32 bytes), which the caller chooses per build or per world;
- the static world at start: one box floor, `floor_half_extents` (each above 0) at `floor_center`, in the world category,
  blocking the six mapped categories;
- `spawn_point_count` (0 to 8) and `spawn_points`: the ring-out spawn placements, for **every** peer (merge M-3);
- `has_kill_plane` (0 or 1) and `kill_plane_height`, the ring-out kill plane override;
- three co-op fields (co-op design §6.5, without the rate limit; §11): `max_players` (1 to 8), the session's seats;
  `max_local_players_per_connection` (1 to 4), the indices a connection may hold; `seat_primary_on_connect` (0 or 1),
  whether the server seats index 0 when a connection attaches. Any other value is `OGB_INVALID_ARGUMENT`. They are the
  authority's admission rules, not the world's, so they are not in the world identity, and an authority and its clients may
  differ in them. On a client only `max_players` has an effect: the number in its session-full notice.

`ogb_peer_config_init` gives: the role, `bind_port` 7777 for an authority and 0 for a client, `server_port` 7777 at
127.0.0.1, a zero seed, a 30 × 1 × 30 m floor with its top at height 0 (half extents 15, 0.5, 15 at (0, −0.5, 0)), no spawn
points (the authored eight stay), no kill-plane override (−5 m stays), and the co-op fields 8, 4 and 1 (og-brawler's
`hardPlayerCeiling` and `maxLocalPlayersPerClient`, each pinned to the header's `OGB_MAX_BRAWLERS` and
`OGB_MAX_LOCAL_PLAYERS` by a `static_assert`).

**The game config.** `ogb_peer_create` builds `StdSessionHost<BrawlerBevyTraits>(backend, endpointConfig, gameConfig)`.
The game config is og-brawler's `BrawlerStdGameConfig`: the spawn points as placements named `spawn_00` … `spawn_07` in
config order (two digits, so the roster's name sort keeps the author's order; std-game design Q11), the kill plane as
`killPlaneHeight`, and `maxPlayers` and `maxLocalPerConnection` from the co-op fields, the same two numbers the seat desk
gets (§11). The game's `beforeWorldBuild` seeds the spawn table and writes the kill plane on every role. The ABI never
writes the session's static data itself (G-06).

**The world identity** is og-net's 32-byte `buildIdentity` (design D12). og-net's server refuses a client whose identity
differs at the handshake (`RejectReason::BuildMismatch`); the client logs `[OGNet.Conn] down id=0 reason=Rejected
reject=BuildMismatch` and reports `OGB_LINK_DISCONNECTED` with `OGB_DISCONNECT_REJECTED`. The bytes, little-endian:
1. the magic `OGBI` and the layout version 2 (two `u32`; task 77b raised it from 1, so a pre-77b peer is refused);
2. the 32 seed bytes;
3. the backend token's length (`u32`) and its characters;
4. the floor's six floats (bit patterns);
5. the spawn-point count (`u32`) and the used points' floats;
6. the kill-plane flag (`u8`) and its height (0 when the flag is 0);
7. with a world manifest only (`ogb_peer_config_world_identity`, `ogb_peer_create_world`): the magic `OGBW`, the
   world's 32 bytes, then the reserved set, its count R (`u32`) and each reserved key's value (`u64`), ascending
   (`OgbWorld-rationale.md` §3, §5).

The 32 bytes are four FNV-1a 64 lanes, each written little-endian: lane *k* hashes the byte *k* followed by those bytes,
the widening rule og-terrain's `WorldManifest` identity uses. The ports, the addresses and the role are not in it, so an authority and its clients agree. Rows of
`spawn_points` beyond `spawn_point_count` are not in it either, as they are not used.

**Seen failing (G-02 and merge M-3).** With the kill-plane lines dropped from the identity in a scratch build, the client
given a different kill plane was admitted: link connected, the session started. With the spawn points dropped, the
client given a different eighth spawn point was admitted. Both cases pass on the clean build.

## 6. The brawler session

`BrawlerBevyTraits` (`cpp/capi/BrawlerBevyTraits.h`) derives from og-brawler's `BrawlerStdTraits<ogbCapi::EngineTraits>`
for its aliases and `worldConfig`, and names:
- `Game = BrawlerStdGame<ogbCapi::EngineTraits>` (task 4b);
- `ogbCapi::EngineTraits`: og-simulation-jolt's `StdJoltEngineTraits<ogsimhoststd::Engine, &ogsimhoststd::logLine>` with
  its `WorldHost` replaced by `StreamingWorldHost`, a `JoltTickWorldHost` that reaches the streaming doors (task 11;
  `OgbWorld-rationale.md` §7). Without a world its streamed slots are 0 and it behaves as the base;
- `NetConfig`: 60 Hz, `kSimNetWireTokenFragment = ogsimnet::kWireTokenFragment`, and a `static_assert` that 60 equals
  og-simulation's `TimeConfig{}.tickFrequency`.

The header also holds the program's one `SimulatableOwnerTraits<SimulatableBrawler>`, the Std link's channel on both sides
(G-01). The brawler's static data is og-brawler's `StaticData{}` (`BrawlerStdTraits::makeStaticData`), which equals Unreal's
shipped movement defaults; task 4a's notes list each value and its source. The session's netcode config is the six values
og-brawler-unreal's engine config ships in its `[OGNetcode]` section, as og-sim-session's headless scenario uses them:
`RelayDelayFloorTicks=6`, `ResimTriggerPolicy=OnDisagreement`, `RedundancyFrames=3`, `RelayResendEntries=2`,
`ClockDilation=On`, `ClockDilationSetpoint=Common`.

**One frame** (`ogb_peer_frame`):
- **On the authority**, og-net's connection events are counted first (`connections_joined`, `connections_left`), then
  og-sim-host's frame. Its seat desk (og-sim-session's `SessionAuthorityPlayers`, started with the co-op fields, §11) seats
  each connection's primary player when it attaches (with `seat_primary_on_connect`), and each joiner the client asks for; the game's `seatEntity` gives
  each seat its sim id. The game places a primary brawler at its spawn slot's point (`BrawlerStdGame::afterBodiesCreated`):
  the first free slot, so the first client stands at `spawn_00` and the second at `spawn_01`. A joiner stands beside its
  primary (§11). `cpp/capi/` writes no placement or slot code (std-game design §4.6); the first placement has no occupancy
  preference (D-6).
- **On a client**, og-sim-host's frame, then `serviceClientFrame`: the connection events (the link state, and the local
  players' `onConnected` and `onDisconnected`), the server's refusals, and the roster's local entries (§11). Before the
  start the frame only learns the own sim id: the roster's local entry of index 0 (G-07). After it, `adoptRoster` registers
  every roster entry not yet known once the runtime's bind step for it is `Ready`: a remote one with no input provider, a
  local one with its local index and its input mailbox. Every client brawler, the own one included, is adopted this way
  (task 76d, G-18): the own brawler is the roster's local entry of index 0, so it is adopted as a local entity with its
  input mailbox, as the start used to add it. Each client peer turns og-sim-host's client start on at creation
  (`startClientsAtAuthority()`), so `adoptRoster` adopts an entry only once og-sim-net holds an authority state for it and
  the C side's start gate accepts that state (`OgbWorld-rationale.md` §13); the brawler then starts at the authority's
  position. A peer without a world has no ground to wait for, so its gate accepts the first held state. **Seen failing:**
  with the direct add restored in a scratch build, `OgbWorld.Session.AClientStartsItsOwnBrawlerAtTheAuthoritysPositionOnLoadedGround`
  aborts at og-sim-host's start check in `StdPort::bodiesCreated`; with `startClientsAtAuthority()` removed, it aborts at
  the C side's check that a registered brawler was started by the gate. A roster removal unregisters through og-sim-host's
  core.
- **The roster's two readers.** Before the start the client reads its roster mirror (`client()->roster()`) on the frame
  thread, as task 4 did; og-sim-net's locked bindings are filled only once a session is attached. After the start it reads
  the locked bindings through `StdSessionHost::forEachRosterEntry` (`forEachListedEntry`).
- The stop rule of the backlog did not apply: a client registers every brawler from the roster alone.

**Input.** `ogb_peer_set_scripted_input` posts og-brawler's `SyncedPlayerInput` (the aim, the two attacks, the move stick,
the world move direction, the triggered action and the flags, field by field) to the mailbox of the local player's brawler
(§3). The step reads
the newest post, or the neutral input before the first. The authority refuses (G-05).

## 7. The log sink

`ogb_set_log_sink(fn, ctx)` installs one process-wide sink; null removes it. Each peer's log context forwards every line,
from every thread of that peer, to the sink: og-sim-host's lines, og-net's backend and endpoint lines, and og-brawler's
`OGBLOG_G` lines (`installGameLoggers` sets ogblog's global sink to the engine traits' log function, which writes to the
calling thread's peer context). The level is `OGB_LOG_ERROR` for a line that starts with `[Error]`, `OGB_LOG_WARNING` for
`[Warning]`, `OGB_LOG_INFO` otherwise. The sink is called under a mutex: after `ogb_set_log_sink` returns, the old sink is
never called again, and the sink must not call back into the ABI. The `line` pointer is valid only during the call: a
sink that keeps a line copies it. Lines carry no peer tag; one peer per process is the
design (D4).

## 8. Reserved names

Declared so later phases extend version 0 rather than break it. Task 4 reserved `ogb_peer_set_controls`' `ogb_controls`
with the `struct_size` + `abi_version` prefix (design §14); task 17b appended its fields and implemented it (§13), and
its 8-byte prefix size still returns `OGB_NOT_IMPLEMENTED`.

Task 4 also reserved `ogb_peer_present(peer, ogb_present*)`, `ogb_humanoid_model(ogb_humanoid_model_data*)` and
`ogb_palette(ogb_palette_data*)`; task 16 appended their fields and implemented them (§12), and their 8-byte prefix size
still returns `OGB_NOT_IMPLEMENTED`.

Task 4 also reserved the six local-player functions; task 54 implemented them (§11). It reserved
`ogb_peer_world_wanted(peer, ogb_world_wanted*)` and `ogb_peer_world_offer(peer, const ogb_world_offer*)` too; task 11
appended their fields and implemented them, and their 8-byte prefix size still returns `OGB_NOT_IMPLEMENTED`
(`OgbWorld-rationale.md` §2).

The reserved structs still reserved hold only their prefix; their fields are the later tasks' to append.

## 9. The compile-time checks

Before any include, `OgbCapi.cpp` refuses to compile:
- **without `/fp:precise`** on MSVC, or with `/fp:fast`, `/fp:strict` or `/fp:contract`. Unreal's simulation modules
  compile with `FPSemantics = FPSemanticsMode.Precise`.
- **with `/arch`:** `__AVX__`, `__AVX2__` or `__AVX512F__` is defined. No Unreal module sets `MinCpuArchX64`.
- **without `NDEBUG`.** Jolt's layouts follow it, and Rust links the release CRT (`OgbBuild-rationale.md` §4).
- **without `OG_CHECKS_LIVE`.** The CMake target defines it, so a failed `OG_CHECK` prints and exits 3 instead of compiling
  out under `NDEBUG` (design D2; og-simulation's `OGAssert.h`), as og-sim-host's test executables do.

After the Jolt includes, it also refuses Jolt's `JPH_USE_AVX`, `JPH_USE_AVX2`, `JPH_USE_AVX512` or `JPH_USE_FMADD`. It
asserts the spawn-point capacity against og-brawler's `brawlerRingout::kMaxSpawnPoints`, the identity's 32 bytes against
og-net's `buildIdentity`, and the disconnect-reason mapping against og-net's `DisconnectReason`. `ogb_peer`'s member order
(the log context, then the backend, then the host) is a `static_assert`, because the host's threads log into the context and
its endpoint calls the backend until it is destroyed. A second one keeps the peer's `StreamedChanges` before the host,
whose world host drains it (`OgbWorld-rationale.md` §7). The header asserts a 64-bit target, and `OgbCapi.cpp` pins the
counters' terrain fields at byte 80 and the reserved world structs' first appended field at byte 8. Task 16's asserts tie
the palette's counts to `vizPalette`'s, the pose-frame flags to `brawlerPresentation`'s and the fov axes to
`dAttackCameraBehaviour::FovAxis`, and pin the first appended field of `ogb_present`, `ogb_humanoid_model_data` and
`ogb_palette_data` at byte 8. Task 57's ties `OGB_CAMERA_SOLO` and `OGB_CAMERA_SHARED` to og-brawler's `CameraView`.

**Exceptions:** the library compiles with `/GR- /EHs-c- /wd4577` and `_HAS_EXCEPTIONS=0`, the combination the og
repositories' header-check targets use. So no C++ exception can cross the C boundary (design D2). Without
`_HAS_EXCEPTIONS=0`, `<ostream>` warns C4530 under `/EHs-c-`. **Warnings:** the library builds at the compiler's default
warning level, as the og libraries do.

## 10. The C++ tests

`ogb_capi_tests` (Catch2, tag `[ogb]`, only with `OGB_BUILD_TESTS=ON`) holds `cpp/tests/OgbCapiTest.cpp` (task 2's three
cases: the version, the token and its truncation) and the files in `cpp/capi/tests/`:
- `OgbHeaderC.c` compiles the header as C11 (an `#error` if `__cplusplus` is defined) with three offsets asserted; the C++
  side asserts the same offsets, and a case calls the C function.
- `OgbCapiValidationTest.cpp`: the config checks field by field (the co-op fields' ranges included), the identity (each of
  seed, floor, spawn points and kill plane changes it; ports, unused rows and the co-op fields do not), every peer
  function's refusals (the six local-player functions on the authority, on a created client and on an opened client
  that is not connected), a bound port, and every peer function called from another thread, each list's element size
  (wrong sizes refused, the version 0 size accepted), the counters' two sizes (§1), a connected client's `OGB_NO_LOCAL_PLAYER`
  and `OGB_LOCAL_PLAYER_LIMIT` with the limit notice, and a coverage case that makes one producing call per status
  itself, so it passes alone and in any order.
- `OgbCapiSessionTest.cpp`, over UDP on 127.0.0.1 with ephemeral ports, each peer on its own frame thread
  (`OgbCapiTestKit.h`'s `PeerThread`): an authority alone through create, open, start, 2 s of frames, stop and destroy, with
  its start-up lines through the log sink; the config's kill plane reaching the game (a spawn point at 2 m rejected against
  a 1.5 m plane and its 1 m margin, seen in the seed's log lines); a second start; a client with the authority's world admitted, and one with a
  different spawn point or kill plane refused; two clients, the second started after the first is registered, each
  brawler's x and z at its spawn point on all three peers within 1e-3 m (measured: 0 m in 22 runs). Task 54's co-op
cases are in §11.

Task 11 added `OgbWorldTest.cpp`, `OgbWorldSessionTest.cpp` and `OgbWorldSeamTest.cpp` (`OgbWorld-rationale.md` §10), and
changed three cases here: the reserved-name case calls the world list functions with their full and their 8-byte prefix
sizes, the wrong-thread case makes 21 calls (with `ogb_peer_world_released`), and the every-status case also produces
`OGB_HASH_MISMATCH` and `OGB_NOT_WANTED` with a world peer of its own. A case takes the counters' 80-byte size, and
task 13's `CountersTakeTheTerrainGateSizeAndFillOnlyItsFields` the 104-byte one. Task 16 changed the reserved-name case (the
present, the model and the palette are served at their full size and refused at 8 bytes; the camera functions' refusals),
the wrong-thread case (23 calls) and the every-status case, and added `OgbCameraTest.cpp` (`OgbCamera-rationale.md` §5). Task 57
added `OgbCameraCoopTest.cpp`, the camera over a join and a leave (`OgbCamera-rationale.md` §5).

The Rust tests in `og-brawler-sys` check the version and the token through the Rust link (`OgbCrates-rationale.md` §3), and
the safe crate `og-brawler`'s tests drive this ABI from Rust (`OgbCrates-rationale.md` §8).

## 11. Local co-op (task 54)

A client adds and removes local players through the authority's seat desk. og-sim-host's Std host and og-brawler's
`BrawlerStdGame` do the host side (og-brawler-bevy task 51b); this ABI configures the desk, feeds each client's
`LocalPlayerSet` (og-brawler's `BrawlerLocalPlayers.h`) and exposes both.

**The functions** (client only: `OGB_WRONG_ROLE` on the authority; frame thread only, G-03):

| Function | Does | Refuses with |
|---|---|---|
| `ogb_peer_local_player_join(peer, &index)` | `LocalPlayerSet::joinIndex`: the lowest index from 1 up that is not wanted. Sends a Join for it, then marks it wanted and `OGB_LOCAL_PLAYER_REQUESTED`, and returns the index | `OGB_INVALID_ARGUMENT` (null `index`), `OGB_BAD_STATE` unless opened or started, `OGB_NOT_CONNECTED`, `OGB_LOCAL_PLAYER_LIMIT` (indices 1 to 3 all wanted: nothing is sent, and the limit notice starts) |
| `ogb_peer_local_player_leave(peer, &index)` | `LocalPlayerSet::leaveIndex`: the highest wanted index, never 0. Sends a Leave for it, then marks it `OGB_LOCAL_PLAYER_LEAVING`, and returns the index | as join, but `OGB_NO_LOCAL_PLAYER` instead of the limit |
| `ogb_peer_local_player_request(peer, op, index)` | the explicit form, for a host with its own rule: `OGB_LOCAL_PLAYER_JOIN` or `OGB_LOCAL_PLAYER_LEAVE` for index 0 to 3. Sends it, then marks the set as join and leave do. A Leave of index 0 is answered `PrimaryStays` by a server that seats the primary | `OGB_INVALID_ARGUMENT` (another op, index 4 or more), `OGB_BAD_STATE`, `OGB_NOT_CONNECTED` |
| `ogb_peer_local_players(peer, out, element_size, &count)` | one `ogb_local_player {state, sim_id, last_refusal, refusal_serial}` per index 0 to 3: `count` is 4, and the rest of the caller's 8-element array is not written. `sim_id` 0 is none; `last_refusal` is an `OGB_REFUSAL_*` value, 0 before the first. Any phase | `OGB_INVALID_ARGUMENT` (null `out` or `count`), `OGB_BAD_SIZE` (§1) |
| `ogb_peer_local_player_notice(peer, out, capacity, &length)` | the notice to draw now, with `ogb_backend_token`'s copy contract; `length` 0 when there is none. The texts are og-brawler's `localPlayerLimitNoticeText(4)` and `localPlayerSessionFullNoticeText(max_players)`, each shown for `kLocalPlayerLimitNoticeSeconds` (4 s) after its cause, on the steady clock | `OGB_INVALID_ARGUMENT` (null `length`, null `out` with a capacity) |
| `ogb_local_coop_key_names(&add, &remove)` | process-wide: og-brawler's `kLocalCoopKeyNames`, `Tab` and `End`, as C strings that live as long as the process. A `static_assert` checks that each view ends at its literal's NUL | `OGB_INVALID_ARGUMENT` (a null pointer) |

Each checks in §3's order: the handle, the thread, its pointers, the element size, its values, the role, the phase, the
connection, then `LocalPlayerSet`'s rule. That is task 4's review note N2's order; the reserved versions checked the role
right after the pointers. "Connected" is the link state `OGB_LINK_CONNECTED`. A request is sent first and marked in the
set only once sent: when the link has no server connection the function returns `OGB_NOT_CONNECTED`, logs
`[Warning][OgbCapi.LocalPlayer] request op=… index=… not sent: no server connection`, and leaves the set unchanged.

**The constants** are og-brawler's values, each pinned by a `static_assert`: `OGB_LOCAL_PLAYER_ABSENT`, `_REQUESTED`,
`_LIVE` and `_LEAVING` are `brawlerLocalPlayers::State`; `OGB_LOCAL_PLAYER_JOIN` and `_LEAVE` are `Op` (the wire's op bytes);
`OGB_REFUSAL_NOT_SUPPORTED` to `OGB_REFUSAL_SPAWN_FAILED` are `Refusal` (the wire's reason bytes; 7, the retired `Busy`, is
unassigned) and `OGB_REFUSAL_NONE` is 0.

**The counters** (appended to `ogb_counters`, §1):
- `local_player_requests`: the requests this client sent, the re-joins after a reconnect included.
- `local_player_refusals`: the refusals this client took from its link.
- `local_player_refusals_dropped`: the link's `localPlayerRefusalsOverflowed()`, the refusals its 16-entry queue dropped
  while full (task 53's re-review). Each increase logs `[Warning][OgbCapi.LocalPlayer] <n> refusal(s) dropped by the link's
  full queue, <total> in all`. A dropped Leave refusal can leave an index `Leaving` while its brawler is still listed.
- `local_inputs_dropped`: scripted inputs for an index of 1 to 3 that was not `OGB_LOCAL_PLAYER_LIVE` (§3).
- `seats_free`: the desk's `seatsFree()` on a started authority, 0 otherwise.

The first four are a client's; they stay 0 on the authority. The server's own request and refusal counts are og-sim-net's
`SimNetServerStats`, written on the runner, which the frame thread does not read.

**The client, each frame** (`serviceClientFrame`, after og-sim-host's frame, opened or started):
1. **The connection events.** `Connected`: `LocalPlayerSet::onConnected` returns the wanted indices of 1 to 3 that are
   `Absent`, and a Join is sent for each, so wanted players come back after a reconnect. `Disconnected`: `onDisconnected`
   makes every index `Absent` and keeps what is wanted.
2. **The refusals.** `takeLocalPlayerRefusals` hands over the link's queue. Each is mapped to og-brawler's enums
   (`ogbLocalPlayerMap::refusalOf`, `opOf`), logged `[OgbCapi.LocalPlayer] refused op=… index=… reason=…`, and given to
   `onRefused` with the steady-clock time. og-brawler may not include og-sim-net (co-op design §6.4), so the ABI maps the two
   enums: one `case` per og-sim-net value, and a `static_assert` per row.
3. **The roster.** The local entries are listed (sim id and index, §6's two readers). An id listed last frame and gone now
   goes to `onRosterRemoved`; each listed one to `onRosterLocal`. The map is kept for `ogb_peer_brawlers`' `local_index`.
4. **The changes.** Each index whose state or sim id changed logs `[OgbCapi.LocalPlayer] index=… state=… simId=…`. Each
   sent request logs `[OgbCapi.LocalPlayer] request op=… index=…`.

**The authority.** `ogb_peer_start_session` hands og-sim-host the desk config (`deskConfigOf`): `maxPerConnection` is
`max_local_players_per_connection`, `maxTotal` is `max_players`, and `seatPrimaryOnAttach` is `seat_primary_on_connect`. The
game config carries the same two numbers (§5), so the desk and `BrawlerSeatPolicy` agree.
- The Std host builds the desk on an authority only, polls it in each frame before the registration pump, and seats each
  granted seat through the game's `seatEntity`.
- `BrawlerStdGame::seatEntity` takes the sim id from `BrawlerSeatPolicy::allocateSimId`. For an index of 1 or more it calls
  `placeAt` with `joinerPosition`: on a ring of 1.5 m around the primary's latest authority pose. Index 0 stands at its
  spawn slot (`BrawlerRoster`). The authority logs `[Admission] maxPlayers=… maxLocalPerConnection=… (SessionConstants)`, or
  `(config)` when a field differs from og-brawler's constant.
- og-net's admit hook is og-sim-host's `StdAdmission`, installed on every server. It compares the build identity first
  (`BuildMismatch`), then refuses `ServerFull` when no seat is free. The ABI no longer calls `admitConnections`, the host's
  path without a desk, which refuses to run beside one.

**Seen failing** (task 54's controls, each restored byte-equal by sha256):
- **The refusal map, one row swapped** (`IndexOutOfRange` and `AlreadySeated` exchanged): the build stops with C2338 on both
  rows' `static_assert`s.
- **The desk's config left empty** (the start given no desk config, the authority on `admitConnections`): the join case
  fails. Index 1 goes `Absent`, `Requested`, `Absent`, and its `last_refusal` is 1, `NotSupported`.
- **The handshake refusals with the desk's admit hook** (task 4's review note N1): the two refusal cases of §10 run on a
  server with a desk, so through `StdAdmission`. In a scratch copy of the tree with `StdAdmission::decide`'s identity
  compare disabled, both mismatched clients were admitted: link connected, session started, no `BuildMismatch` line. The
  hook's own guard is G-01 of og-sim-host's `StdSessionHost-guards.md`.
- **`placeAt`** not called in a scratch copy of `BrawlerStdGame::seatEntity`: the joiner's first authority pose was
  (−3, 1.9973, 3), its slot's point `spawn_01`, 8.5369 m from its primary, and the case's 2 m bound failed. On the clean tree
  it is 1.5000 m in every run: the joiner at (4.5, 1.06, −3), its primary at (3, 1.06, −3).
- **The own brawler as any local entry** (G-07): the join-before-start case's own sim id was 2, the joiner's, against 1.

**The tests** (`OgbCapiSessionTest.cpp`, over UDP on 127.0.0.1, each peer on its own frame thread):
- **`ALocalPlayerJoinsBesideItsPrimaryOverUdpAndLeaves`:** 100 frames after the own brawler is registered, a join. Index 1
  goes `Absent`, `Requested`, `Live` (with a sim id other than the own), then, 120 frames after `Live` and a leave,
  `Leaving` and `Absent`. While live, `ogb_peer_brawlers` lists two local brawlers with indices 0 and 1. After the leave
  the joiner is no longer listed. Two requests, no refusal. The server's `seats_free` goes 7, 6, 7 (after an optional 8
  before the client's seat). The joiner's first applied authority pose is within 2 m of its primary's in the same frame.
  The `[Admission]` line, two grants and the joiner's grant and vacate lines appear.
- **`AServerWithOneLocalPlayerPerConnectionRefusesAJoinWithIndexOutOfRange`:** the server's
  `max_local_players_per_connection` is 1. The join returns index 1, which goes `Absent`, `Requested`, `Absent`, with
  `last_refusal` `OGB_REFUSAL_INDEX_OUT_OF_RANGE` and `refusal_serial` 1. The `(config)` admission line, one grant.
- **`AClientThatJoinsBeforeItsStartKeepsIndexZeroAsItsOwnBrawler`:** the client joins while opened, both indices go live,
  then the start takes index 0's sim id as its own.
- **`RefusalsBeyondTheLinksQueueAreCountedAndWarned`:** 24 Leaves of index 3 in one frame. Every refusal is taken or
  counted as dropped, at least one is dropped, and the warning is logged. Measured: 16 taken and 8 dropped in 10 of 10
  runs.
- In `OgbCapiValidationTest.cpp`, **`AConnectedClientRefusesALeaveWithOnlyThePrimaryAndAFifthLocalPlayerWithTheNotice`:** a
  leave with only player 0 is `OGB_NO_LOCAL_PLAYER`; three joins return 1, 2 and 3; the fourth is `OGB_LOCAL_PLAYER_LIMIT`,
  sends nothing, and the notice is the limit text.

**A leave clears the player's input** (task 57): `serviceClientFrame` resets the scripted aim and input of each index that
was `Live` before the frame's local-player update and is not after it, and `sweepControls` drops the controls of a sim
id the roster no longer lists. So a player that joins again at that index starts with none, not with the last ones the
previous player posted; until its host posts again, its brawler is presented with no local input, as a remote one.

The timing assumptions the cases first made and had to drop: a refusal can arrive within one frame of its request, so a
case records the state right after each call as well; and a server's first frame can already see the primary seated.

## 12. Presentation and the camera (task 16)

Task 16 appended the fields of three reserved structs (§8) and added three camera functions, so a host can draw the
brawlers with og-brawler's own body mesh and colours and place Unreal's camera. Each extends version 0 rather than
breaking it: the reserved structs' 8-byte prefix size still returns `OGB_NOT_IMPLEMENTED`, and the bindings script's
check reports the bindings equal to the header (`OgbCrates-rationale.md` §2).

| Function | Contract | Refuses with |
|---|---|---|
| `ogb_peer_present(peer, ogb_present*)` | once started, one `ogb_pose_frame` per applied pose: og-brawler's `brawlerPresentation::poseFrameOf` of the presenter's root, so the frame Unreal's character draws. `poses` points into an array the peer owns until its next `ogb_peer_present`; `pose_count` is its length (0 before the start, on either role). With the full 168-byte struct (task 19) also the visualization draw list's views, valid until the next `ogb_peer_frame` (§14); the 24-byte struct gets the poses only | the reserved-list prefix (§1), at 24 or 168 bytes; `OGB_BAD_SIZE` unless `element_size` is `sizeof(ogb_pose_frame)` |
| `ogb_humanoid_model(ogb_humanoid_model_data*)` | process-wide: og-brawler's brawler body mesh, `buildBrawlerModel` of the default visualization data and the static movement data's capsule half height and ride height. Positions, normals, uvs, tangents (f32 ×3, ×3, ×2, ×4 per vertex), u32 triangle indices, and the model origin's offset from the root. Built once; the pointers stay valid until the process ends (G-15) | the reserved-list prefix; `OGB_INVALID_ARGUMENT` (null, `reserved0` not 0) |
| `ogb_palette(ogb_palette_data*)` | process-wide: og-brawler's `vizPalette`: the ten brawler tints (linear RGBA f32) and the fifteen visualization colours (sRGB RGBA bytes) | as the model |
| `ogb_camera_settings_init(settings*)` | fills `ogbCamera::Settings`' defaults: og-brawler's director defaults (the iso rotation and `OrbitCameraSettings`' defaults), a 0.12 m probe, the collision test on (`OgbCamera-rationale.md` §1, §4) | `OGB_INVALID_ARGUMENT` (null) |
| `ogb_peer_set_camera_settings(peer, settings*)` | replaces the client's camera settings with a new director (every rig seeds again) and clears G-14's cache | the prefix; `OGB_INVALID_ARGUMENT` (a value not finite, a flag above 1, an fov axis above `OGB_FOV_AXIS_SHORTER`, a probe or a boom length not above 0, an fov outside (0°, 180°), a stick deadzone outside [0, 1)); `OGB_WRONG_ROLE` on the authority |
| `ogb_peer_camera(peer, local_index, aspect, ogb_camera_view*)` | the client's one camera at viewport `aspect`, og-brawler's director over every listed local brawler (G-22), stepped once per peer frame (G-14); every valid `local_index` gets the same view. `mode` is `OGB_CAMERA_SOLO` (one listed brawler) or `OGB_CAMERA_SHARED` (two or more) with the eye, its rotation (x, y, z, w), the vertical fov in radians, the horizontal fov in degrees, the view pitch and yaw, and the flags `OGB_CAMERA_COLLIDED`, `OGB_CAMERA_RESEEDED` (the solo rig re-seeded at the iso rotation this frame, on a Shared → Solo turn) and `OGB_CAMERA_BLENDING` (within the 0.25 s blend); a Solo view also has its sim id, boom, pivot and unswept eye, and a Shared one has 0 there. `OGB_CAMERA_NONE` while no local brawler is listed | the prefix; `OGB_INVALID_ARGUMENT` (index 4 or more, an aspect not finite or not above 0); `OGB_WRONG_ROLE` on the authority; `OGB_BAD_STATE` unless opened or started |

- **The pose frame:** the sim id, the tint index, `OGB_POSE_FRAME_LOCAL`, `OGB_POSE_FRAME_SUPPORTED` and
  `OGB_POSE_FRAME_FROZEN`, the machine state and the active attack sequence, the root (the presented position), the
  facing quaternion and the guard's up. A local brawler's facing follows its last scripted aim direction
  (`ogb_peer_set_scripted_input`'s `aim_direction`); with none posted yet, `poseFrameOf` takes no local input, as for a
  remote brawler. A brawler driven by controls (§13) takes their live sample as its local input instead.
- **The camera** is `ogbCamera::Camera`, og-brawler's camera director and the spring arm's sweep
  (`OgbCamera-rationale.md`), one per peer, run on the frame thread inside `ogb_peer_camera`. It lists index 0's own
  brawler and each Live local player's, in index order, once each has an applied pose and a pose frame (G-22). A listed
  brawler's pivot is its pose frame's root, its ground the pose frame's guard up and SUPPORTED flag; the delta is the
  period `ogb_peer_frame` was last given. Look, aim stick and block-look come from each player's controls (§13), and
  are zero for a player no host drives by controls. Each listed index's controls then stage the view's forward as
  their camera forward, Solo or Shared, so a player's stick is relative to the camera on screen.
- **The sweep** uses the client's viz query, `editVizQuery()` of og-sim-host's runtime, which OG_CHECKs that it is not the
  free-running authority, so the authority refuses the camera by role first. The probe sphere is registered on the first
  swept call as a `worldOnly` volume and registered again when the probe radius changes; og-simulation-jolt's
  `JoltSpatialQueryAdapter` has no unregister, so a changed radius leaves the old volume registered and unused.
- **One viewport:** `local_index` takes 0 to 3 and is checked, but every index gets the one view: the director keeps a
  rig per listed brawler and chooses Solo or Shared itself, as Unreal's camera controller does on its one viewport.
- **The mode values:** `OGB_CAMERA_SOLO` and `OGB_CAMERA_SHARED` are og-brawler's `CameraView` values plus one, a
  `static_assert` (§9); `OGB_CAMERA_NONE` is no view.

## 13. The controls (task 17b)

`ogb_peer_set_controls` takes one local player's devices each frame (`ogb_controls`, 80 bytes: flags, a scheme, the move
keys, both sticks, the mouse motion, the cursor and the ray through it). The C++ side calls exactly the code Unreal
calls: og-brawler's `BrawlerInputCollection`, one per local brawler from its roster Add to its Remove, fed by the
handlers, staged in `updateGameThreadCache`'s order, published before the steps and read by `buildPlayerInput` on the
step thread. The fields, their signs, the per-frame path and the tests are in `OgbControls-rationale.md`; the provider
and the frame order are G-19 and G-20.

- **Before the start** a client may post controls once it knows its own sim id; they reach the collection but nothing
  is staged or published until the session starts.
- **Scripted input** keeps working for a brawler no host drives by controls. Once a brawler is driven, its provider reads
  the controls only (G-19).

## 14. The visualization draw list (task 19)

A started client runs og-brawler's `visualizeBrawler` for every listed brawler at the end of `ogb_peer_frame`, into one
`vizDrawList::BasicVizDrawList`, and `ogb_peer_present` returns that list as flat views appended to `ogb_present` (24 to
168 bytes; the 24-byte struct is still accepted and its tail untouched). The ABI, the frame path, `BasicPeerViz`, the
allocation rule and the tests are in `OgbPresent-rationale.md`; the guards are `OgbPresent-guards.md` and G-21.

## 15. The HUD draw list (task 37b)

`ogb_peer_hud` builds og-brawler's HUD draw list from the peer's own state, and `ogb_hud_build` builds it from a state
the caller scripts; both return it as flat views. The ABI, the live gather, the golden and the tests are in
`OgbHud-rationale.md`; its guards are `OgbHud-guards.md`, and the gather's are G-24 and G-25.

## 16. Gameplay events and match commands (task 29)

**Events.** `ogb_peer_poll_events` returns the gameplay events the peer read from its brawlers' states: ring-out deaths,
respawns and hits, each predicted, confirmed or never confirmed. The ABI, where they are read, the ledger and its rules
are in `OgbEvents-rationale.md`; its guards are `OgbEvents-guards.md`, and the C ABI's are G-30 (the world position) and
G-31 (a client's storage is its prediction).

**Commands.** `ogb_command` (24 bytes: `struct_size`, `abi_version`, `kind`, `connection`, `local_index`, reserved; filled
by `ogb_command_init`) and `ogb_peer_command` let an authority host run matches itself:

- `OGB_COMMAND_START_MATCH` seats the primary brawler of every connection now, and of each that connects while the match
  runs, once per connection per match. It logs `[OgbCapi.Command] start_match connected=<n>`, and each seat
  `spawned conn= index= id=`.
- `OGB_COMMAND_STOP_MATCH` removes every brawler a command seated (`despawned ... why=stop_match`) and ends the match.
- `OGB_COMMAND_SPAWN` and `OGB_COMMAND_DESPAWN` seat or remove one connection's primary.
  `ogb_peer_connections` lists the connection ids, authority only.

A seat is counted with the session desk (`hostCharacterAdded`), which refuses past the desk's cap
(`OGB_LOCAL_PLAYER_LIMIT`), and the brawler comes from the game's own `seatEntity`, at the slot the game picks, as a
connection's primary seated on connect would. The C ABI keeps its commanded seats itself: on a disconnect it removes
them (`why=disconnected`) and returns each to the desk (G-26).

Refusals, in this order: `OGB_INVALID_ARGUMENT` for a null peer, `OGB_WRONG_THREAD` off the frame thread,
`OGB_INVALID_ARGUMENT` for a null command, the prefix check's status as for every versioned struct, `OGB_WRONG_ROLE`
off the authority, `OGB_INVALID_ARGUMENT` for an
unknown kind, `OGB_BAD_STATE` before `OGB_PHASE_STARTED` or while `seat_primary_on_connect` is on (G-27),
`OGB_INVALID_ARGUMENT` for a `local_index` other than 0 (G-28), `OGB_NOT_CONNECTED` for an unknown connection, and
`OGB_BAD_STATE` to spawn a seat that is held or to despawn one no command seated.

**A client's own id.** A client whose primary is removed and seated again is given a new id. The frame follows the
roster's primary to it and logs `[OgbCapi.Own] own_sim_id <old> -> <new>` (G-29).

**Tests:** `OgbEventsSessionTest.cpp`: the match round trip with a client (refusals, start, stop, a restart, the client's
re-seat and own id, the client's confirmed deaths), a successful despawn and a spawn into the freed seat of a one-seat
server (`why=despawn`), and the refusals off the authority, before start and while the desk seats primaries; the
scenario `host_match` (`Scenario-rationale.md` §10).
