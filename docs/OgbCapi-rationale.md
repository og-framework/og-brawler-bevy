<!-- SPDX-License-Identifier: BUSL-1.1 -->
# The C ABI, version 0: `og_brawler.h`, `og_brawler_capi` and its C++ tests

For `include/og_brawler.h`, `cpp/capi/OgbCapi.cpp`, `cpp/capi/BrawlerBevyTraits.h`, `cpp/tests/OgbCapiTest.cpp` and the
files in `cpp/capi/tests/`. The prohibitions are in `OgbCapi-guards.md`.

<!-- lint-external-ref: stdint.h -- the C standard library header, not a file of this tree -->
<!-- lint-external-ref: spawn_07 -- a placement name made at run time by the "spawn_%02u" snprintf in cpp/capi/OgbCapi.cpp, so no code spells it -->
<!-- lint-external-ref: ogb_capi_tests -- a CMake target, the add_executable in cpp/CMakeLists.txt; the lint does not index CMake files -->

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
- **The handle is opaque** (`ogb_peer`), and every function returns an `ogb_status` (`int32_t`), except the three
  process-wide ones that cannot fail (`ogb_abi_version`, `ogb_backend_token`, `ogb_set_log_sink`).
- The header is plain C (`stdint.h`, `extern "C"`), so it serves Rust today and any later caller (Godot GDExtension, C#).

## 2. The statuses

| Status | When |
|---|---|
| `OGB_OK` (0) | done |
| `OGB_INVALID_ARGUMENT` | a null pointer where one is needed, a null output array with a capacity above 0, a value out of range or not finite, a reserved field that is not 0 |
| `OGB_BAD_SIZE`, `OGB_BAD_VERSION` | a struct's `struct_size` or `abi_version` is not version 0's; a list's `element_size` is not its element's version 0 `sizeof` (`OGB_BAD_SIZE`) |
| `OGB_WRONG_THREAD` | a peer function called on a thread other than the peer's frame thread (§4) |
| `OGB_BAD_STATE` | a call out of the lifecycle's order (§4) |
| `OGB_ALREADY_STARTED` | a second `ogb_peer_start_session` on one peer, also after a stop (G-04) |
| `OGB_NOT_READY` | a client has no roster entry of its own yet: `ogb_peer_start_session` and `ogb_peer_set_scripted_input` wait for it; frame and retry. A client the server refused never gets one and returns `OGB_NOT_READY` forever: read `link_state` and `disconnect_reason` (`ogb_peer_info_get`) to tell a refusal from a wait |
| `OGB_WRONG_ROLE` | input on the authority (G-05), or a client-only call on the authority |
| `OGB_OPEN_FAILED` | `ogb_peer_open` could not bind the socket |
| `OGB_NOT_IMPLEMENTED` | a reserved function (§8), or a reserved co-op config field set to anything but its default |
| `OGB_LOCAL_PLAYER_LIMIT`, `OGB_NOT_CONNECTED`, `OGB_NO_LOCAL_PLAYER` | reserved for local co-op (tasks 49–55); version 0 never returns them |

## 3. The functions

| Function | Contract | Refuses with |
|---|---|---|
| `ogb_abi_version()` | returns `OGB_ABI_VERSION` (0) | — |
| `ogb_backend_token(out, capacity)` | `jolt:<16 hex digits>`, the token Unreal's build identity prints (`OgbBuild-rationale.md` §3); `snprintf`'s contract: returns the full length, writes at most `capacity - 1` characters and a NUL, `out` may be null when `capacity` is 0; computed once per process | — |
| `ogb_set_log_sink(fn, ctx)` | process-wide, callable from any thread (§7) | — |
| `ogb_peer_config_init(config, role)` | fills version 0's defaults (§5) | `OGB_INVALID_ARGUMENT` (null, a role that is neither `OGB_ROLE_AUTHORITY` nor `OGB_ROLE_CLIENT`) |
| `ogb_peer_config_identity(config, out[32])` | the world identity `ogb_peer_create` would give og-net (§5) | the config checks below; `OGB_INVALID_ARGUMENT` for a null output |
| `ogb_peer_create(config, &peer)` | validates the config, builds the peer; the calling thread becomes its frame thread; `*peer` is null on any refusal | `OGB_INVALID_ARGUMENT`, `OGB_BAD_SIZE`, `OGB_BAD_VERSION`, `OGB_NOT_IMPLEMENTED` (§5) |
| `ogb_peer_open(peer)` | binds the socket; a client connects | `OGB_BAD_STATE` unless just created; `OGB_OPEN_FAILED` |
| `ogb_peer_start_session(peer)` | starts the session; a client also queues its own brawler | `OGB_BAD_STATE` before open; `OGB_ALREADY_STARTED`; `OGB_NOT_READY` (client) |
| `ogb_peer_frame(peer, dt)` | one frame (§6) | `OGB_INVALID_ARGUMENT` (dt negative or not finite); `OGB_BAD_STATE` unless opened or started |
| `ogb_peer_stop(peer)` | closes the link and stops the session | `OGB_BAD_STATE` unless opened or started |
| `ogb_peer_destroy(peer)` | stops the peer if it runs, then frees it | `OGB_INVALID_ARGUMENT`, `OGB_WRONG_THREAD` (the peer is then not freed) |
| `ogb_peer_info_get(peer, info)` | role, phase, link state and disconnect reason, the bound port, the own sim id (0 until known) | prefix checks |
| `ogb_peer_counters(peer, counters)` | frames, registered brawlers, registration refusals, connections joined and left (authority), the prediction and authority ticks and the clock's stalls, skips and hard resyncs (from the display snapshot, once started) | prefix checks |
| `ogb_peer_brawlers(peer, out, element_size, capacity, &count)` | the registered brawlers `{sim_id, local_index, is_local}`; `count` is the total, at most `capacity` are written; `local_index` is 0 for the client's own brawler and `OGB_NO_LOCAL_INDEX` otherwise | `OGB_INVALID_ARGUMENT` (null `count`, null `out` with a capacity); `OGB_BAD_SIZE` (`element_size` is not `sizeof(ogb_brawler)`, §1) |
| `ogb_peer_poses(peer, out, element_size, capacity, &count)` | the presenter's poses `{sim_id, flags, local f32[3], rotation f32[4] (x, y, z, w), world f64[3]}`; `OGB_POSE_APPLIED` once the presenter wrote it, `OGB_POSE_HAS_ROTATION` when it carries one (identity otherwise); `world = anchor + local` | as `ogb_peer_brawlers`; `OGB_BAD_SIZE` unless `element_size` is `sizeof(ogb_pose)` |
| `ogb_peer_anchor(peer, out[3])` | the anchor in f64 metres; 0 in version 0 (design §14.1; task 13 moves it) | `OGB_INVALID_ARGUMENT` |
| `ogb_peer_set_scripted_input(peer, local_index, input)` | the synced input fields of the client's own brawler, posted to its mailbox for the next steps | `OGB_INVALID_ARGUMENT` (index not 0, a float not finite, an attack byte above 1, `reserved0` not 0), prefix checks, `OGB_WRONG_ROLE` on the authority, `OGB_BAD_STATE` unless opened or started, `OGB_NOT_READY` |
| `ogb_peer_set_controls(peer, local_index, controls)` | reserved for task 17 (the raw controls) | the same checks as scripted input to the role test; then `OGB_NOT_IMPLEMENTED` |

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
- **`ogb_peer_open` probes the bind first.** og-sim-host's `StdSessionHost::open` aborts through an `OG_CHECK` when og-net's
  endpoint does not start. The ABI binds a scratch socket with the same address and port, closes it, and returns
  `OGB_OPEN_FAILED` if that bind fails, so a port in use is a status, not an abort. A bind that fails between the probe and
  the real one still aborts; a product change that makes `open` return a result would remove the probe.

## 5. The config and the world identity

`ogb_peer_config` (204 bytes):
- `role`; `bind_address` (IPv4; 0.0.0.0 is any) and `bind_port` (0 asks for an ephemeral port; `ogb_peer_info_get` reports
  the bound one); a client's `server_address` (IPv4) and `server_port`, both required;
- `build_identity_seed` (32 bytes), which the caller chooses per build or per world;
- the static world at start: one box floor, `floor_half_extents` (each above 0) at `floor_center`, in the world category,
  blocking the six mapped categories;
- `spawn_point_count` (0 to 8) and `spawn_points`: the ring-out spawn placements, for **every** peer (merge M-3);
- `has_kill_plane` (0 or 1) and `kill_plane_height`, the ring-out kill plane override;
- three co-op fields reserved for tasks 49–55 (`max_players`, `max_local_players_per_connection`,
  `seat_primary_on_connect`, co-op design §6.5, without the rate limit): 0 or the shipped default (8, 4, 1) is accepted,
  anything else is `OGB_NOT_IMPLEMENTED`; version 0 is one local player per client.

`ogb_peer_config_init` gives: the role, `bind_port` 7777 for an authority and 0 for a client, `server_port` 7777 at
127.0.0.1, a zero seed, a 30 × 1 × 30 m floor with its top at height 0 (half extents 15, 0.5, 15 at (0, −0.5, 0)), no spawn
points (the authored eight stay) and no kill-plane override (−5 m stays).

**The game config.** `ogb_peer_create` builds `StdSessionHost<BrawlerBevyTraits>(backend, endpointConfig, gameConfig)`.
The game config is og-brawler's `BrawlerStdGameConfig`: the spawn points as placements named `spawn_00` … `spawn_07` in
config order (two digits, so the roster's name sort keeps the author's order; std-game design Q11), and the kill plane as
`killPlaneHeight`. The game's `beforeWorldBuild` seeds the spawn table and writes the kill plane on every role. The ABI never
writes the session's static data itself (G-06).

**The world identity** is og-net's 32-byte `buildIdentity` (design D12). og-net's server refuses a client whose identity
differs at the handshake (`RejectReason::BuildMismatch`); the client logs `[OGNet.Conn] down id=0 reason=Rejected
reject=BuildMismatch` and reports `OGB_LINK_DISCONNECTED` with `OGB_DISCONNECT_REJECTED`. The bytes, little-endian:
1. the magic `OGBI` and the layout version 1 (two `u32`);
2. the 32 seed bytes;
3. the backend token's length (`u32`) and its characters;
4. the floor's six floats (bit patterns);
5. the spawn-point count (`u32`) and the used points' floats;
6. the kill-plane flag (`u8`) and its height (0 when the flag is 0).

The 32 bytes are four FNV-1a 64 lanes, each written little-endian: lane *k* hashes the byte *k* followed by those bytes,
the widening rule og-terrain's `WorldManifest` identity uses. The ports, the addresses and the role are not in it, so an authority and its clients agree. Rows of
`spawn_points` beyond `spawn_point_count` are not in it either, as they are not used.

**Seen failing (G-02 and merge M-3).** With the kill-plane lines dropped from the identity in a scratch build, the client
given a different kill plane was admitted: link connected, the session started. With the spawn points dropped, the
client given a different eighth spawn point was admitted. Both cases pass on the clean build.

## 6. The brawler session

`BrawlerBevyTraits` (`cpp/capi/BrawlerBevyTraits.h`) derives from og-brawler's `BrawlerStdTraits<StdJoltEngineTraits<…>>`
for its aliases and `worldConfig`, and names:
- `Game = BrawlerStdGame<StdJoltEngineTraits<ogsimhoststd::Engine, &ogsimhoststd::logLine>>` (task 4b);
- `NetConfig`: 60 Hz, `kSimNetWireTokenFragment = ogsimnet::kWireTokenFragment`, and a `static_assert` that 60 equals
  og-simulation's `TimeConfig{}.tickFrequency`.

The header also holds the program's one `SimulatableOwnerTraits<SimulatableBrawler>`, the Std link's channel on both sides
(G-01). The brawler's static data is og-brawler's `StaticData{}` (`BrawlerStdTraits::makeStaticData`), which equals Unreal's
shipped movement defaults; task 4a's notes list each value and its source. The session's netcode config is the six values
og-brawler-unreal's engine config ships in its `[OGNetcode]` section, as og-sim-session's headless scenario uses them:
`RelayDelayFloorTicks=6`, `ResimTriggerPolicy=OnDisagreement`, `RedundancyFrames=3`, `RelayResendEntries=2`,
`ClockDilation=On`, `ClockDilationSetpoint=Common`.

**One frame** (`ogb_peer_frame`):
- **On the authority**, `admitConnections` first: each connected client gets one brawler with the next sim id, owned by
  its connection, and a lost connection removes it. Then og-sim-host's frame. The game places a new brawler at its spawn slot's
  point (`BrawlerStdGame::afterBodiesCreated`): the first free slot, so the first client stands at `spawn_00` and the second
  at `spawn_01`. `cpp/capi/` writes no placement or slot code (std-game design §4.6); the first placement has no occupancy
  preference (D-6).
- **On a client**, og-sim-host's frame, then the connection events (the link state), then the roster. Before the start the
  frame only learns the own sim id. After it, every roster entry that is not the client's own and not yet known is
  registered once the runtime's bind step for it is `Ready`, with no input provider; the own brawler was registered at the
  start, local, with its input mailbox. A roster removal unregisters through og-sim-host's core.
- The stop rule of the backlog did not apply: a client registers every brawler from the roster alone.

**Input.** `ogb_peer_set_scripted_input` posts og-brawler's `SyncedPlayerInput` (the aim, the two attacks, the move stick,
the world move direction, the triggered action and the flags, field by field) to the own brawler's mailbox. The step reads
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

Declared now so later phases extend version 0 rather than break it. Each checks in §3's order (handle, thread, pointers,
prefix or element size, values, role), then returns `OGB_NOT_IMPLEMENTED`:
- with the `struct_size` + `abi_version` prefix (design §14): `ogb_peer_present(peer, ogb_present*)`,
  `ogb_humanoid_model(ogb_humanoid_model_data*)`, `ogb_palette(ogb_palette_data*)`,
  `ogb_peer_world_wanted(peer, ogb_world_wanted*)`, `ogb_peer_world_offer(peer, const ogb_world_offer*)`, and
  `ogb_peer_set_controls`' `ogb_controls`;
- local co-op (co-op design §6.5), client only (`OGB_WRONG_ROLE` on the authority): `ogb_peer_local_player_join`,
  `ogb_peer_local_player_leave`, `ogb_peer_local_player_request` (an index of 4 or more is `OGB_INVALID_ARGUMENT`),
  `ogb_peer_local_players(peer, out[8], element_size, &count)` (`ogb_local_player {state, sim_id, last_refusal,
  refusal_serial}`, up to 8; `OGB_BAD_SIZE` unless `element_size` is `sizeof(ogb_local_player)`, §1),
  `ogb_peer_local_player_notice`, and the process-wide `ogb_local_coop_key_names`.

The reserved structs hold only their prefix today; their fields are the later tasks' to append.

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
its endpoint calls the backend until it is destroyed.

**Exceptions:** the library compiles with `/GR- /EHs-c- /wd4577` and `_HAS_EXCEPTIONS=0`, the combination the og
repositories' header-check targets use. So no C++ exception can cross the C boundary (design D2). Without
`_HAS_EXCEPTIONS=0`, `<ostream>` warns C4530 under `/EHs-c-`. **Warnings:** the library builds at the compiler's default
warning level, as the og libraries do.

## 10. The C++ tests

`ogb_capi_tests` (Catch2, tag `[ogb]`, only with `OGB_BUILD_TESTS=ON`) holds `cpp/tests/OgbCapiTest.cpp` (task 2's three
cases: the version, the token and its truncation) and the files in `cpp/capi/tests/`:
- `OgbHeaderC.c` compiles the header as C11 (an `#error` if `__cplusplus` is defined) with three offsets asserted; the C++
  side asserts the same offsets, and a case calls the C function.
- `OgbCapiValidationTest.cpp`: the config checks field by field, the identity (each of seed, floor, spawn points and kill
  plane changes it; ports and unused rows do not), every peer function's refusals, a bound port, and every peer function
  called from another thread, each list's element size (wrong sizes refused, the version 0 size accepted), and a coverage
  case that makes one producing call per version 0 status itself, so it passes alone and in any order.
- `OgbCapiSessionTest.cpp`, over UDP on 127.0.0.1 with ephemeral ports, each peer on its own frame thread
  (`OgbCapiTestKit.h`'s `PeerThread`): an authority alone through create, open, start, 2 s of frames, stop and destroy, with
  its start-up lines through the log sink; the config's kill plane reaching the game (a spawn point at 2 m rejected against
  a 1.5 m plane and its 1 m margin, seen in the seed's log lines); a second start; a client with the authority's world admitted, and one with a
  different spawn point or kill plane refused; two clients, the second started after the first is registered, each
  brawler's x and z at its spawn point on all three peers within 1e-3 m (measured: 0 m in 22 runs).

The Rust tests in `og-brawler-sys` check the version and the token through the Rust link (`OgbCrates-rationale.md` §3), and
the safe crate `og-brawler`'s tests drive this ABI from Rust (`OgbCrates-rationale.md` §8).
