<!-- SPDX-License-Identifier: BUSL-1.1 -->
# The C ABI's guards

Prohibitions for `include/og_brawler.h`, `cpp/capi/OgbCapi.cpp` and `cpp/capi/BrawlerBevyTraits.h`. Each has a tag at its
site. Ids are never reused.

## G-01 — one `SimulatableOwnerTraits<SimulatableBrawler>` per program

- **Site:** `cpp/capi/BrawlerBevyTraits.h`, the specialization.
- **Prohibition:** do not define another `SimulatableOwnerTraits<SimulatableBrawler>` in any translation unit that is linked
  with `og_brawler_capi` (a test, a Rust binary's C++), and do not change its two owners away from
  `ogsimhoststd::Channel<SimulatableBrawler>`.
- **Consequence:** two specializations break the one-definition rule without a diagnostic. The linker keeps one body of
  each inline function of `SimulationNetSync<SimulatableBrawler>` and `SimulationInputResolution<SimulatableBrawler>`, and
  one of the two programs' owners calls the other's code. og-brawler's task 4a measured 24 such shared functions between
  its Std case and the mock owners of og-brawler-tests' main test binary, and gave the Std case a binary of its own for
  that reason.
  og-sim-session's `SessionRuntime` asserts that both owners are its channel type, which is the Std link's `Channel`.
- **What breaks if it moves:** it must be seen before `OgbCapi.cpp` names `ogbCapi::Host`. It is in the traits header for
  that reason; a copy in a test file is the second definition this guard forbids.

## G-02 — the kill plane stays in the world identity

- **Site:** `cpp/capi/OgbCapi.cpp`, `worldIdentityOf`, the two kill-plane lines.
- **Prohibition:** do not drop the kill plane, the spawn points or any later static-data override of `ogb_peer_config` from
  the identity's bytes.
- **Consequence:** every peer seeds the ring-out spawn table and tests deaths with these values (`BrawlerStdGame`'s
  `beforeWorldBuild` writes them on every role). A client with a different kill plane or different spawn points is then
  admitted, and its brawlers die and respawn where the authority's do not. That is a standing divergence, corrected
  again and again, never refused.
- **Seen failing:** see `OgbCapi-rationale.md` §5.
- **What breaks if it moves:** the identity is computed once, in `ogb_peer_create`, from the config the game is built from.
  An override added after the identity, or read from somewhere else, is outside it.
  - og-net compares the identity only when no admit hook is set; with a hook, the hook alone decides (task 4's review note
    N1). Every Std server has one, og-sim-host's `StdAdmission`, which compares the identity before it refuses a full
    session (og-sim-host's `StdSessionHost-guards.md` G-01). An admit hook of this ABI's own, or a Std host whose hook
    checked only the free seats, would admit a client with another kill plane or other spawn points. Seen failing:
    `OgbCapi-rationale.md` §11.

## G-03 — the frame-thread check comes first

- **Site:** `cpp/capi/OgbCapi.cpp`, `enter`.
- **Prohibition:** do not remove the check, and do not let a peer function do any work before it.
- **Consequence:** the game instance has no lock. Its hooks, `placeAt` and its accessors run on the peer's frame thread
  (og-sim-host's `StdSessionHost-rationale.md` §12). Registration, unregistration, the present and the link's frame
  service are frame-thread operations in og-sim-session's `SessionThreads.h`. A call from another thread races them.
- **Seen failing:** with the check disabled in a scratch build, none of the wrong-thread case's 20 calls returned
  `OGB_WRONG_THREAD`: 10 did their work (`OGB_OK`; the other thread opened, stopped and destroyed the peer), 7 returned
  `OGB_WRONG_ROLE` and 3 `OGB_NOT_IMPLEMENTED`.
- **What breaks if it moves:** the frame thread is the thread that called `ogb_peer_create`. A check placed after the
  peer's state is read already raced.

## G-04 — a second start returns `OGB_ALREADY_STARTED`

- **Site:** `cpp/capi/OgbCapi.cpp`, `ogb_peer_start_session`, the phase test.
- **Prohibition:** do not let a peer reach `StdSessionHost::startSession` a second time, after a stop either.
- **Consequence:** the second start calls the game's `beforeWorldBuild` again, and `BrawlerRoster::seedSpawnPoints`'s
  `OG_CHECK` that the table is seeded once fails: the process prints the check and exits 3. One session per peer is the
  design (std-game design §6); a new session is a new peer.
- **Seen failing:** with the test removed in a scratch build, the second start printed `OG_CHECK failed:
  !m_spawnPointsSeeded (…BrawlerRoster.h:72)` and the test executable exited 3.
- **What breaks if it moves:** the test must come before anything `startSession` does, the client's readiness test
  included.

## G-05 — the authority refuses scripted input and controls

- **Site:** `cpp/capi/OgbCapi.cpp`, `checkInputRole`, which `ogb_peer_set_scripted_input` and `ogb_peer_set_controls` both
  call.
- **Prohibition:** do not post input on the authority.
- **Consequence:** the authority samples no input: `SessionThreads.h` gives it no `SampleInput` row, and the characters
  the seat desk registers (og-sim-host's `seatGranted`) carry no input provider. Their input arrives from the clients over the wire. A post would
  land in a mailbox that nothing reads, and the caller would believe it drove a brawler.
- **Seen failing:** with either call's role test removed in a scratch build, the validation case got `OGB_BAD_STATE` (scripted
  input) or `OGB_NOT_IMPLEMENTED` (controls) on the authority instead of `OGB_WRONG_ROLE`.
- **What breaks if it moves:** the test sits after the argument checks, so a bad argument is reported as such on both
  roles.

## G-06 — the ABI never writes the session's static data

- **Site:** `cpp/capi/OgbCapi.cpp`, `ogb_peer_start_session`, the `startSession` call.
- **Prohibition:** do not call `runtime().editStaticData()` (or write the static data any other way) from `cpp/capi/`.
  An override goes into `BrawlerStdGameConfig`, through the game, and into the world identity (G-02).
- **Consequence:** the game's `beforeWorldBuild` seeds the spawn table and writes the kill plane after its own checks, in
  Unreal's order (the seed is once, and before the composition exists). A write from the ABI bypasses those checks and,
  unless it is also hashed, the handshake (std-game design R9).
- **What breaks if it moves:** nothing, as long as every static-data change goes through the game's config.

## G-07 — the own brawler is the roster's local entry of index 0

- **Site:** `cpp/capi/OgbCapi.cpp`, `ownSimIdOf`, the index test.
- **Prohibition:** do not take the client's own sim id from any local roster entry (`isLocal()`, the first or the last one).
- **Consequence:** since task 54 a client's roster can list several local entries, one per local player. A client that
  joins a local player before its own start (allowed once connected) can list the joiner too. Taken as the own brawler,
  the joiner would be registered at the start as the own brawler, `own_sim_id` would name it, and index 0's scripted
  input would drive it, while the real primary is adopted later as one more local brawler.
- **Seen failing:** with the test replaced by `entry.isLocal()` in a scratch build, the join-before-start case's own sim id
  was 2, the joiner's, against 1 (`OgbCapi-rationale.md` §11).
- **What breaks if it moves:** `ogb_peer_start_session` and the opened client's frame both read the own sim id through
  `ownSimIdOf`; a second reader must make the same test.
