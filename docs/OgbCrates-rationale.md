<!-- SPDX-License-Identifier: BUSL-1.1 -->
# The Rust crates, the bindings script and the stand-in app

For `crates/og-brawler-sys`, `crates/og-brawler`, `tools/gen_bindings.ps1` and `apps/standin`. The prohibitions are in
`OgbCrates-guards.md`. `crates/og-terrain` (MPL-2.0, task 7) holds the terrain-provider contract and its three stand-in
providers, with no dependency; its own document is `docs/TerrainProviderContract.md`. og-brawler depends on it since
task 11 (§10); the licence direction allows it (BUSL code may use MPL code; og-terrain uses no BUSL code). `crates/bevy_og_brawler` and the
headless stand-in (task 6) have their own documents, `BevyOgBrawler-rationale.md` and `Standin-rationale.md`.

<!-- lint-external-ref: libclang.dll -- Visual Studio's libclang, not a file of this tree -->
<!-- lint-external-ref: stdint.h -- the C standard library header, not a file of this tree -->
<!-- lint-external-ref: vcruntime.h -- a header of Visual Studio's MSVC toolset, not a file of this tree -->
<!-- lint-external-ref: sal.h -- a header of Visual Studio's MSVC toolset, not a file of this tree -->
<!-- lint-external-ref: NonSend -- Bevy's non-Send resource parameter (bevy_ecs), not a file of this tree -->
<!-- lint-external-ref: LIBCLANG_PATH -- the environment variable clang-sys (bindgen's libclang loader) searches, set in tools/gen_bindings.ps1, a script the lint does not index -->
<!-- lint-external-ref: --target=x86_64-pc-windows-msvc -- clang's target option with the MSVC x86-64 target triple, not a name of this tree -->
<!-- lint-external-ref: debug_assert_eq! -- Rust std's macro, called in crates/og-brawler/src/peer.rs; std's macros are not declared in this tree -->

## 1. og-brawler-sys: the generated bindings

- **`src/bindings.rs` is generated** by `tools/gen_bindings.ps1` from `include/og_brawler.h` and kept in the repository,
  so a normal `cargo build` needs no libclang (design D2). Never edit it by hand: change the header, run the script, and
  commit both.
- **`src/lib.rs`** includes it as a private module and re-exports every item, allows the C names
  (`non_camel_case_types`, `non_upper_case_globals`), and adds `check_abi_version`.
- **The build script** builds `cpp/` and links it (`OgbBuild-rationale.md` §4–§6).

**`check_abi_version`** calls `ogb_abi_version()` once per process (a `OnceLock`) and compares it with the header's
`OGB_ABI_VERSION`. It returns the linked version on a mismatch. `og-brawler` calls it in `PeerConfig`'s constructors,
`Peer::create` and `install_log_sink`, before any other C call of theirs, and turns a mismatch into `Error::AbiMismatch`.
`abi_version()` and `backend_token()` do not check it.

**The layout tests.** bindgen writes one `const _: () = { … };` block per struct. It asserts at compile time the struct's
size, its alignment and every field's offset, the values libclang computed from the header. A binding that disagrees with
the header's layout therefore fails to compile; the header asserts each size and alignment for C and C++ too
(`OgbCapi-rationale.md` §1). They are compile-time assertions, not `#[test]` functions: bindgen 0.73 emits them in this form.

## 2. The bindings script, `tools/gen_bindings.ps1`

```
pwsh -NoProfile -File tools/gen_bindings.ps1            # regenerate src/bindings.rs
pwsh -NoProfile -File tools/gen_bindings.ps1 -Check     # regenerate in memory and compare; exit 1 when different
```

- **`-Check`** regenerates into memory and compares the bytes with the kept `src/bindings.rs`. It prints `EQUAL` and
  exits 0, or prints `DIFFERENT`, the first differing line of both, and exits 1. It writes nothing.
- **`-Header <path>`** reads another header (default `include/og_brawler.h`); `-Bindgen <path>` names the executable
  (default: `bindgen` on `PATH`, else `~/.cargo/bin/bindgen.exe`).
- **Seen failing (task 5):** with `ogb_peer_config`'s `bind_port` and `server_port` swapped in a scratch copy of the header,
  `-Check -Header <copy>` printed `DIFFERENT`, first difference at line 23 (kept `pub bind_port: u16,`, generated
  `pub server_port: u16,`), and exited 1. The two fields have one type, so the header's size and alignment asserts did not
  see the swap; the generated offsets did. The real header and `bindings.rs` kept their sha256.

**Provenance.**
- **bindgen** is `bindgen-cli` 0.73.2, installed with `cargo install bindgen-cli --version 0.73.2 --locked`. The script
  refuses any other version, because another bindgen can write other bytes.
- **libclang** is Visual Studio's: `vswhere` finds the latest installation, and `LIBCLANG_PATH` is set to its
  `VC\Tools\Llvm\x64\bin`, which holds `libclang.dll`. The script prints the `clang --version` of that folder (19.1.5 on
  2026-11-30) but does not pin it. A Visual Studio update that changes the output is what `-Check` reports.
- **The file** is two header lines (the SPDX line and the docs pointer) and bindgen's output, with LF line endings and no
  byte-order mark.

**bindgen's options and why:**

| Option | Why |
|---|---|
| `--rust-target 1.85.0`, `--rust-edition 2024` | edition 2024, the workspace's; 1.85 is its first release. bindgen then writes `unsafe extern "C"` |
| `--use-core` | `::core::ffi` types, so the file does not depend on `std` |
| `--disable-header-comment`, `--no-doc-comments` | no comment in the file (the comment rule); the header carries none to copy |
| `--with-derive-default` | every struct derives `Default`, so `og-brawler` builds zeroed structs without `unsafe` |
| `--merge-extern-blocks`, `--sort-semantically` | one `extern` block, and the items grouped by kind: the types, the constants, the layout tests, then the functions, each group in header order |
| `--allowlist-function 'ogb_.*'`, `--allowlist-type 'ogb_.*'`, `--allowlist-var 'OGB_.*'` | only the ABI's names, none of the C library's |
| `--formatter rustfmt` | the output is what `cargo fmt --all --check` accepts unchanged |

**Clang's options:** `-x c -std=c11` (the header is C; its tests compile it as C11), `--target=x86_64-pc-windows-msvc`
(the only target `build.rs` accepts), `-ffreestanding` (clang's own `stdint.h` defines the fixed-width types; without it, clang
includes the MSVC toolset's `stdint.h`, `vcruntime.h` and `sal.h`, so the output would depend on the installed toolset), `-Wno-pragma-once-outside-header` (the header is the main file of the parse).

**What bindgen makes of the header's macros:** every `#define` of a non-negative integer becomes a `u32` constant,
`OGB_OK` and the other statuses included, while `ogb_status` is `i32`. `og-brawler` converts with `as` at each comparison
(§4).

## 3. The tests of og-brawler-sys, `tests/abi.rs`

- `abi_version_is_the_expected_one` calls `ogb_abi_version()` and asserts it against a literal expected value, 0. It
  also asserts that the value equals the crate's `OGB_ABI_VERSION`.
- `backend_token_is_unreals_jolt_token` asserts that the token equals Unreal's and that the returned length matches.
- `the_checked_abi_version_is_accepted` calls `check_abi_version` twice; both return `Ok`.

They run through the Rust link of the C++ libraries, so a link or CRT mismatch fails them. Task 2 saw the first two fail
with an expected version of 1 and an expected token of `jolt:0000000000000000`.

## 4. og-brawler: the safe API

Each public item carries a one-line `///` summary (D10); the rationale lives here. Every fallible function returns
`og_brawler::Result<T>`.

| Item | What | Errors |
|---|---|---|
| `PeerConfig::authority()`, `PeerConfig::client(server)` | `ogb_peer_config_init`'s version 0 defaults for the role (`OgbCapi-rationale.md` §5); a client's server address | `AbiMismatch` |
| `bind(addr)`, `bind_port(port)`, `server(addr)`, `build_identity_seed(seed)`, `floor(center, half_extents)`, `spawn_points(points)`, `kill_plane(height)`, `max_players(n)`, `max_local_players_per_connection(n)` | builder calls by value, each `#[must_use]`; `kill_plane(None)` keeps og-brawler's plane; the two co-op limits (task 55) are the ABI's `max_players` (1–8) and `max_local_players_per_connection` (1–4), outside the world identity | none here: `Peer::create` and `identity` validate |
| `role()`, `bind_address()`, `server_address()`, `as_raw()` | read the config | — |
| `PeerConfig::identity()` | `ogb_peer_config_identity`: the 32 bytes og-net's handshake compares | the config's refusals (`InvalidArgument`, …) |
| `Peer::create(&config)` | `ogb_peer_create`; the calling thread becomes the frame thread | `AbiMismatch`, `InvalidArgument`, `BadSize`, `BadVersion` |
| `open`, `start_session`, `frame(Duration)`, `stop` | the lifecycle (`OgbCapi-rationale.md` §4) | `BadState`, `OpenFailed`, `AlreadyStarted`, `NotReady` (a client before the server's roster names it) |
| `info()` | `PeerInfo {role, phase, link_state, disconnect_reason, bound_port, own_sim_id}` | — in practice |
| `counters()` | `Counters`, `ogb_counters`' fields | — in practice |
| `brawlers()`, `brawlers_into(&mut Vec)` | `Brawler {sim_id, local_index: Option<u8>, is_local}` | — in practice |
| `poses()`, `poses_into(&mut Vec)` | `Pose {sim_id, applied, has_rotation, local f32[3], rotation (x, y, z, w), world f64[3]}` | — in practice |
| `anchor()` | the anchor, f64 metres: the world's, 0 for a floor peer | — in practice |
| `present_into(&mut Vec<PoseFrame>)` | `ogb_peer_present`, copied out at once: `PoseFrame {sim_id, tint_index, local, supported, frozen, machine_state, active_attack_sequence, root, facing (x, y, z, w), guard_up}` (§11) | — in practice |
| `humanoid_model()`, `palette()` | process-wide: `HumanoidModel` (`&'static` slices, G-02) and `Palette` (§11) | `AbiMismatch` |
| `set_camera_settings(&CameraSettings)`, `camera(local_index, aspect)` | `ogb_peer_set_camera_settings` and `ogb_peer_camera`: `Option<CameraView>`, the client's one camera, `None` while no local brawler is presented (§11) | `WrongRole` (authority), `InvalidArgument`, `BadState` |
| `set_scripted_input(local_index, &ScriptedInput)` | og-brawler's synced input fields, posted for the next steps; an index of 1 to 3 that is not live is dropped and counted (`OgbCapi-rationale.md` §3) | `WrongRole` (authority), `InvalidArgument` (index 4 or more, a float not finite), `BadState`, `NotReady` |
| `set_controls(local_index, &Controls)` | one local player's devices this frame (`OgbControls-rationale.md`): `Controls {bound, primary, move_keys, dpad_held, left_stick, right_stick, look, cursor: Option<Cursor>, left_attack, right_attack, hold_guard, toggle_block_look, scheme: Option<MovementScheme>}`; `Cursor {position, ray_origin, ray_direction}` | `WrongRole` (authority), `InvalidArgument` (index 4 or more, a float not finite), `BadState`, `NotReady` |
| `local_player_join()`, `local_player_leave()` | `ogb_peer_local_player_join` and `_leave`: the index asked for (`OgbCapi-rationale.md` §11) | `WrongRole`, `BadState`, `NotConnected`, `LocalPlayerLimit` (join), `NoLocalPlayer` (leave) |
| `local_player_request(LocalPlayerOp, local_index)` | `ogb_peer_local_player_request`, the explicit form | `WrongRole`, `InvalidArgument` (index 4 or more), `BadState`, `NotConnected` |
| `local_players()` | `Vec<LocalPlayer>`, one per index 0 to 3: `LocalPlayer {local_index, state: LocalPlayerState, sim_id: Option<u32>, last_refusal: Option<LocalPlayerRefusal>, refusal_serial}` | `WrongRole` |
| `local_player_notice()` | `Option<String>`, the notice to draw now | `WrongRole` |
| `Peer::local_coop_key_names()` | `LocalCoopKeyNames {add, remove}`, og-brawler's key names as `&'static str` | `AbiMismatch` |
| `role()` | the role the peer was created with | — |
| `abi_version()`, `backend_token()` | task 2's, unchanged | — |
| `install_log_sink()`, `drain_log()`, `log_lines_dropped()`, `LOG_TARGET`, `LOG_CHANNEL_CAPACITY` | the log sink (§5) | `AbiMismatch` |

**Types the compiler checks instead of the C side:**
- `frame` takes a `Duration`, which cannot be negative or NaN, so the C refusal of such a `dt` cannot be reached.
- `ScriptedInput`'s attacks are `bool`, so the C refusal of an attack byte above 1 cannot be reached; `reserved0` is always
  0, and the struct prefix is filled by the crate.
- `Controls`' flags are `bool` fields and its scheme a `MovementScheme`, so the C refusals of an unknown flag and a
  scheme above 4 cannot be reached; `cursor: None` clears `OGB_CONTROLS_CURSOR` and zeroes the cursor fields.
- `Peer` is `!Send + !Sync` (`assert_not_impl_any!(Peer: Send, Sync)`), so `OGB_WRONG_THREAD` cannot be reached from safe
  code (§6). `Peer` is not `Clone` either (`assert_not_impl_any!(Peer: Clone)`): a clone would destroy the handle twice.
- `Brawler::local_index` is `None` for `OGB_NO_LOCAL_INDEX`, and `PeerInfo::own_sim_id` is `None` for 0, which the ABI uses
  for "not known yet". `LocalPlayer::sim_id` is `None` for 0, and `LocalPlayer::last_refusal` is `None` for
  `OGB_REFUSAL_NONE`.
- `LocalPlayerOp` has two variants, so the C refusal of another op byte cannot be reached. `LocalPlayerState` and
  `LocalPlayerRefusal` keep a value this crate does not name in `Other(u32)`, as `Phase` does.

**Lists.** `brawlers_into` and `poses_into` first ask for up to `OGB_MAX_BRAWLERS` (8, the session's cap) elements. When the
returned total is larger, they grow the buffer to it and ask again. They pass `size_of` of the bindgen struct as
`element_size`, which bindgen's layout tests pin to the header's size. The `_into` forms reuse the caller's `Vec`, so a
per-frame read (task 6's `Update`) reuses the same allocation. Their temporary buffer is still allocated on each call.
A session never holds more than 8 brawlers, so no real list takes the growth path. A unit test in `src/peer.rs` drives
`read_list` with a fake C function that reports 12 elements: it asks with capacity 8, then 12, and returns all 12 in
order. **Seen failing (rework 1):** with the growth removed (the list truncated to the first capacity), the test failed.

**Local players (task 54).** `set_scripted_input` takes indices 0 to 3, and `Brawler::local_index` is the roster's index
of a local brawler. The six local-player functions are methods of `Peer`, except `local_coop_key_names`, which is
process-wide in C and an associated function here; it calls `ready()` first, as `Peer::create` does.
- `local_players` passes an 8-element array, the header's `out[8]`, and keeps the `count` the ABI reports (4).
- `local_player_notice` asks for the length with a null buffer and capacity 0, then reads the text into a buffer one byte
  longer. The notice expires on the C side's clock (`kLocalPlayerLimitNoticeSeconds`), so it can expire between the two
  calls; a second length of 0 is then `None`, not `Some("")` (task 54's review, O2; fixed in task 55, `read_notice`).
  A notice that changes to a longer one between the calls is cut to the first length, by the ABI's `snprintf` contract.
- `local_coop_key_names` reads each C string with `CStr::from_ptr`. The ABI's pointers live as long as the process
  (`OgbCapi-rationale.md` §11), which makes the `&'static str` sound; a null pointer or a name that is not UTF-8 is
  `InvalidArgument`.

**Errors.** `Error` has one variant per C status other than `OGB_OK`, named after it (`OGB_WRONG_ROLE` is
`Error::WrongRole`), plus `Unknown(code)` for a code this crate does not name (a later library's) and `AbiMismatch`.
- `status()` maps each variant to its code in one exhaustive `match`, so a new variant does not compile without a code.
- `name()` gives the C name; `Display` prints the name and the code, such as `OGB_WRONG_ROLE (8)`.
- `from_status` is `None` for `OGB_OK`, and otherwise the variant of `NAMED` whose `status()` is the code, else
  `Unknown(code)`.
- **The mapping is kept exhaustive by a test** (`tests/api.rs`), which reads the status block of `include/og_brawler.h`
  (the `#define`s after `typedef int32_t ogb_status;`, up to the blank line). Each code maps to the variant with that
  name and back, and the header holds exactly `NAMED.len() + 1` statuses. A status added to the header fails the test
  until it has a variant, and a variant left out of `NAMED` fails it too. **Seen failing:** with `NoLocalPlayer` left
  out of `NAMED`, the test failed with 14 statuses against 13.

**The `unsafe` blocks.** Each passes the C function pointers to Rust-owned memory that outlives the call:
- a config or input struct borrowed for the call;
- an output struct, prefixed with `struct_size` and `abi_version`;
- an array of `capacity` default elements with its `element_size`;
- the 32-byte identity buffer, or the three-double anchor.

The handle is `NonNull` from `ogb_peer_create`, and only `Drop` destroys it. In `forward_line`, `CStr::from_ptr` reads a
`line` that the ABI keeps valid for the call (`OgbCapi-rationale.md` §7); null is skipped. The two `ogb_backend_token`
blocks hand the C function a 64-byte local buffer and its length. The C side writes at most `capacity` bytes, NUL
included, and the token is 21 bytes, so `CStr::from_ptr` always finds a NUL inside the buffer.

## 5. The log sink

**What happens to a line:**
- **Installed once per process**, at the first `PeerConfig` constructor, `Peer::create` or `install_log_sink`. It calls
  `ogb_set_log_sink(forward_line, null)`. The sink is process-wide (`OgbCapi-rationale.md` §7): every peer in the process
  writes to it. A caller that installs another sink through `og-brawler-sys` replaces it.
- **`forward_line`** runs on whichever C++ thread wrote the line, under the ABI's sink mutex. It copies the line into a
  `String` and pushes it, with its level, into a bounded `std::sync::mpsc::sync_channel` of `LOG_CHANNEL_CAPACITY` (4 096)
  lines with `try_send`. It never blocks and never calls the logger (G-01).
- **When the channel is full,** `try_send` fails at once, the line is dropped, and an atomic counter counts it
  (`log_lines_dropped()`). The next drain that sees the count grow writes one `warn` line on `LOG_TARGET`: `og-brawler: N
  C++ log line(s) dropped: the log channel (4096 lines) was full`.
- **Tested** by the unit test `a_full_channel_drops_counts_and_reports_the_overflow_without_blocking` (`src/log_sink.rs`,
  §8). **Seen failing (rework 1):** with a blocking `send` the test failed after its 10 s timeout (`forward_line blocked on
  a full channel`); with the count removed, `log_lines_dropped()` grew by 0, not 5; with the report removed, the drain
  wrote no `warn` line.

**Who drains.** The Rust side drains on the frame thread:
- **After each lifecycle call:** after `Peer::create`, `open`, `start_session`, `frame` and `stop`, a `try_lock` drain.
  A frame never waits for another thread's drain: if another peer's thread holds the receiver, this frame skips, and that
  thread forwards the lines.
- **After a logger panic:** a user logger that panics inside a drain unwinds through it and poisons the receiver's mutex.
  Both drains recover the receiver from the poison (`std::sync::TryLockError::Poisoned`, `std::sync::PoisonError::into_inner`) and keep
  draining. **Seen failing (rework 1):** with the frame drain's poisoned arm returning 0, as before the rework, the unit
  test `a_frame_drain_recovers_after_a_logger_panic_poisons_the_receiver` failed: the next frame drain forwarded nothing.
- **In `Drop`,** after the destroy, and in `drain_log()`, which anyone may call, for example after the last peer is gone:
  a blocking drain that waits for the receiver.

Each drained line goes to `log::log!` with target `LOG_TARGET` (`og_brawler::cpp`), at `Error` for `OGB_LOG_ERROR`, `Warn`
for `OGB_LOG_WARNING` and `Info` otherwise. The text is the C++ line as written, `[Error]` and `[Warning]` prefixes included.
So the `log` crate's logger runs only on the threads that drain, Bevy's main thread in task 6, never on the C++ threads.

**Why the frame thread drains, not a thread of the crate's own:** the logger then runs at a known point of the frame, with
no extra thread, and `drain_log()` returns only after every line pushed before it has reached the logger. The cost is
latency: a line written by the runner or the I/O thread waits for the next drain. 4 096 lines are 17 lines per frame for
4 s of 60 Hz frames that drain nothing; the 2 s authority test dropped none.

## 6. Threads

- **`Peer` is `!Send + !Sync`.** Its `PhantomData<*mut ()>` marker, and the `NonNull` handle, take both auto traits away.
  `assert_not_impl_any!(Peer: Send, Sync)` fails to compile if either comes back. So the peer stays on the thread that
  created it, which the ABI makes its frame thread (`OgbCapi-rationale.md` §4), and every method, `Drop` included, runs
  there. In Bevy it lives in a `NonSend` resource (design D3).
  - **Seen failing (task 5):** with `unsafe impl Send for Peer {}` added, the assertion failed with `error[E0283]: type
    annotations needed … multiple impls satisfying Peer: AmbiguousIfImpl<_> found`.
  - A scratch test that moves a `Peer` into `std::thread::spawn` fails with `error[E0277]: NonNull<ogb_peer> cannot be
    sent between threads safely` and `error[E0277]: *mut () cannot be sent between threads safely`, each `required because
    it appears within the type Peer`.
  - With `#[derive(Clone)]` on `Peer`, `assert_not_impl_any!(Peer: Clone)` failed to compile in the same way.
- **`PeerConfig` is `Send + Sync`** (plain data; `assert_impl_all!(PeerConfig: Send, Sync)`), so a config can be built on
  one thread and handed to the thread that creates the peer. **Seen failing:** with a `PhantomData<Cell<()>>` field added,
  `error[E0277]: Cell<()> cannot be shared between threads safely` at the assertion.
- **The free functions** (`drain_log`, `log_lines_dropped`, `install_log_sink`, `abi_version`, `backend_token`) may be
  called from any thread.

## 7. Drop

`Drop` reads the phase. If the peer is opened or started, it calls `ogb_peer_stop`, which closes the link and stops the
session. Then it calls `ogb_peer_destroy` and drains the log. Debug builds assert both statuses are `OGB_OK`. A peer is never
destroyed twice: `Peer` is neither `Clone` nor `Copy`, and only `Drop` destroys.
- **Seen failing (task 5):** with `Drop` returning at once, the test `drop_stops_and_destroys_a_running_peer` failed
  (`port … is still bound after drop`). The client test failed too: the authority never saw its connection leave.
- **An equivalent mutant:** with only the stop skipped, every test passes, because `ogb_peer_destroy` stops a running peer
  itself (`OgbCapi-rationale.md` §3). The explicit stop is kept so the order is the crate's and visible.
- **The two `debug_assert_eq!`s cannot fail.** `ogb_peer_stop` refuses only a null handle, another thread or a phase other
  than opened or started. `ogb_peer_destroy` refuses only a null handle or another thread (`OgbCapi-rationale.md` §3).
  The handle is `NonNull`, `Peer` is `!Send`, so `Drop` runs on the frame thread, and the stop is called only in those two
  phases. Were one to fail while a panic unwinds, its own panic would abort the process; that is why they must stay
  unreachable.

## 8. The tests of og-brawler

`tests/api.rs` (no session):
- the status mapping, both directions (§4);
- an unknown code keeps its code, and `Display` names the status;
- each builder call reaches the world identity or not: seed, floor, spawn points and kill plane change it; the bind port
  and `kill_plane(None)` do not; nine spawn points are `InvalidArgument`. A client's default identity equals the
  authority's.
- **`the_local_coop_key_names_are_og_brawlers`:** `Tab` and `End`.
- **`the_controls_reach_the_abi_and_the_authority_refuses_them`** (task 17b): `WrongRole` on the authority, after the
  value check (`InvalidArgument` for a NaN look and for index 4). The unit test `each_control_sets_its_own_flag_and_field`
  (`src/types.rs`) checks `Controls::to_raw`, flag by flag and field by field.
- Task 16's four: the model is one triangle mesh whose two calls return the same slices; the palette's ten opaque tints
  and fifteen opaque colours; `CameraSettings::default()` is Unreal's iso rotation and spring arm; the authority presents
  nothing and refuses the camera (`WrongRole`), after the aspect check (`InvalidArgument`).
- **`the_coop_limits_reach_the_config_stay_out_of_the_identity_and_are_checked_at_create`** (task 55): the defaults are 8
  and 4; the two builders write their own fields and leave the identity unchanged; `Peer::create` accepts 3 and 1 and
  refuses 0 and 9 players, and 0 and 5 per connection, with `InvalidArgument`. **Seen failing:** the per-connection
  builder writing `max_players`.

The unit tests in `src/` (no peer, so no C++ line competes; the two log-sink tests run one at a time behind a mutex, with
their own capturing logger):
- **`a_full_channel_drops_counts_and_reports_the_overflow_without_blocking`:** a spawned thread calls `forward_line`
  `LOG_CHANNEL_CAPACITY + 5` times without a drain, and the test waits at most 10 s for it. Then `log_lines_dropped()` has
  grown by 5. `drain_log()` forwards the 4 096 lines in order, at `Info` on `LOG_TARGET`, plus one `Warn` naming 5; a
  second drain forwards nothing and reports nothing.
- **`a_frame_drain_recovers_after_a_logger_panic_poisons_the_receiver`:** the logger panics on one line inside a frame
  drain, which poisons the receiver; the next frame drain forwards the next line.
- **`a_list_longer_than_its_first_capacity_grows_and_is_read_again`** and **`a_list_refusal_is_its_error`** (`read_list`,
  §4).
- **`a_notice_that_expires_between_its_two_calls_is_none`** (task 55, `read_notice`): a fake that reports 5 and then 0
  gives `None`; 0 at once gives `None`; 5 and 5 give the text. **Seen failing:** without the second check, `Some("")`.

`tests/session.rs`, over UDP on 127.0.0.1 with ephemeral ports. A test logger installed with `log::set_logger` keeps every
record. **The six tests run one at a time** (each holds one static mutex for its whole body), and every peer is dropped,
so drained, before its test ends. The authority test then clears the capture before its peer exists, so every line it
checks is its own peer's (rework 1; before, the other tests ran in parallel and logged the same tags):
- **`an_authority_starts_frames_two_seconds_and_stops_and_its_lines_arrive_through_log`:** create, open (a bound port),
  start, 2 s of frames at about 60 Hz (at least 100, and exactly as many as `counters().frames`), stop, a second start
  refused with `AlreadyStarted`, drop. Then the log holds, at target `LOG_TARGET`, the start-up tags `[SimHost.Mode]`,
  `[SimNet.Host]`, `[LatencyKnobs]`, `[ClockSource.Config]`, `[SimHost.Frame]` and `[SimHost.Backend] backend=jolt
  fingerprint=da3fb8fcd6728b59`. It also holds the seed line `[Warning][Ringout.spawnPoints] seeded from the host: 0
  placement(s) given…` at `Warn`, and no line was dropped. **Seen failing:** with the drain not calling `log`, `no C++ line
  with [SimHost.Mode] reached log`. With warnings mapped to `Info`, the level assertion failed. With `frame` not calling
  the C function, `counters().frames` was 0 against 118.
- **`the_authority_refuses_scripted_input`:** `Err(Error::WrongRole)`.
- **`drop_stops_and_destroys_a_running_peer`:** a second peer on the running peer's port gets `Err(Error::OpenFailed)`,
  and a Rust `UdpSocket` cannot bind it. After the drop, both can.
- **`a_client_joins_an_authority_and_drives_its_brawler`:** an authority on its own thread, a client on the test's. Both
  are given one spawn point at (3, 1.2, −3). The client frames and retries `start_session` while it is `NotReady`, then it
  is connected and knows its sim id. Its own brawler is local with `local_index` `Some(0)`. Its pose reaches the spawn
  point. After 1.5 s of scripted input walking +x, the pose has moved more than 0.5 m in x and less than 0.05 m in z, with
  `world` equal to `local` (anchor 0). The authority saw the brawler, not local and with no local index; one connection
  joined and, after the client's drop, one left, and no brawler remains.
- **`the_local_player_calls_refuse_by_role_and_by_phase`:** on the authority the five peer methods are `WrongRole`. A
  created client's join is `BadState` and a request for index 4 `InvalidArgument`; its four local players are absent with
  no sim id and no refusal, and it has no notice. Opened but not connected, its join is `NotConnected`.
- **`a_client_adds_and_removes_local_players_through_rust`:** a client joins index 1 (`local_player_join` returns 1) and
  asks for index 2 (`local_player_request`). Both go live, and `brawlers()` lists three local brawlers with indices 0, 1
  and 2. Input for index 2 is posted; input for index 3 is dropped and counted (`local_inputs_dropped` 1).
  `local_player_leave` returns 2, a request leaves index 1, both go absent and one local brawler is left. Four requests, no
  refusal, no notice. The authority's fewest free seats were 5.

## 9. standin

Without arguments it prints the ABI version and the backend token; `cargo build -p standin`, a host game's path,
compiles and links the whole C++ set into an executable. In the debug profile that link uses the release CRT
(`OgbBuild-rationale.md` §4). Since task 6 it is the headless stand-in: `Standin-rationale.md`.

## 10. Streamed terrain (task 11)

og-brawler's `world` module wraps the world functions of the C ABI (`OgbWorld-rationale.md` §2) over og-terrain's types:

| Rust | C |
|---|---|
| `WorldConfig::from_manifest(&WorldManifest)` | `ogb_world_manifest_init`, then the manifest's anchor, lattice, bounds, encoding and slot scheme, and `WorldManifest::identity` as the provider identity; refused at once if the library refuses the manifest |
| `WorldConfig::kill_plane_margin`, `client_lead_ticks`, `input_delay_ticks`, `margin_ticks`, `anchor_range_metres` | the manifest's fields of those names |
| `WorldConfig::anchor`, `reach_metres` | the manifest's anchor; the farthest og-terrain's spawn points and match area reach from it, which `from_manifest`, `identity`, `PeerConfig::identity` and `Peer::create` refuse beyond the range as `Error::BeyondAnchorRange` (`OgbWorld-rationale.md` §12) |
| `WorldConfig::identity` | `ogb_world_identity` |
| `PeerConfig::world(Some(world))` | `Peer::create` calls `ogb_peer_create_world`; `PeerConfig::identity` calls `ogb_peer_config_world_identity` |
| `PeerConfig::spawn_points_on(provider, points, clearance)` | the spawn points at (x, z), each `clearance` above `TerrainProvider::height_at`; `Error::InvalidArgument` where the provider has no height |
| `Peer::world_wanted_into`, `Peer::world_released_into` | `ogb_peer_world_wanted`, `ogb_peer_world_released`, read with the list helper; each entry a `WorldChunk { coord, rect }` |
| `Peer::offer_chunk(&Chunk)` | `ogb_peer_world_offer`, the chunk's samples, holes and `Chunk::content_hash` passed by pointer for the call only |
| `chunk_hash(&Chunk)` | `ogb_world_chunk_hash` |
| `Error::HashMismatch`, `Error::NotWanted` | `OGB_HASH_MISMATCH`, `OGB_NOT_WANTED` |
| `Error::BadAnchor`, `Error::WorldTooDeep`, `Error::BeyondAnchorRange` | `OGB_BAD_ANCHOR`, `OGB_WORLD_TOO_DEEP`, `OGB_BEYOND_ANCHOR_RANGE` |
| `Counters`' six terrain fields and `anchor_range_crossings` | `ogb_counters`' |

- **Holes cross as bytes:** og-terrain keeps one `bool` per sample, and a Rust `bool` is one byte holding 0 or 1, which is
  the ABI's hole byte; `assert_eq_size!(bool, u8)` pins the size.
- **No mismatch from the safe API:** `offer_chunk` computes the hash from the chunk it passes, so only a provider bug
  inside og-terrain or a raw caller can send a wrong one. The C tests produce `OGB_HASH_MISMATCH` directly.
- **The chunk is validated before the FFI call.** `og_terrain::Chunk`'s fields are public, so a host's provider can hand
  over a chunk whose hole mask or samples miscount, and the C side reads `sample_count` bytes of holes and samples through
  the pointers. `offer_chunk` and `chunk_hash` call `Chunk::validate` first (N ≥ 1, (N+1)² samples, holes empty or
  (N+1)²) and refuse a failure as `Error::InvalidArgument` without calling the C side. Found by task 11's review (F4).
- **Tests** (`crates/og-brawler/tests/world.rs`): the world identity follows the terrain seed and the kill-plane margin and
  not the lead; the C side's hash equals og-terrain's for an F32 chunk of `SeededTerrain`, the same chunk with an all-clear
  and a one-hole mask, and a U16 chunk and its f32 conversion; spawn points stand their clearance above `FlatTerrain`, and a
  provider without heights is refused; a world peer wants its targets' chunks, refuses a far one and a second offer with
  `NotWanted`, returns `NotReady` until every one is offered, then starts with that many chunks added and none late; a
  chunk with a one-element hole mask, and one with four samples, are refused as `InvalidArgument` by both `offer_chunk`
  and `chunk_hash`, with no offer refused on the C side.
  `tests/api.rs`' unknown-status probe moved from 14 to 16, since 14 and 15 are named now, and with task 13 to 19.
- **Task 13's tests** (`tests/world.rs`): each bad anchor refused with `BadAnchor`, and a datum more than 500 m above the
  terrain's minimum with `WorldTooDeep`; og-terrain spawn points and a match area beyond the range, and a config spawn
  point at the origin with a 30 km anchor, refused with `BeyondAnchorRange` from every entry point; a peer at the test
  anchor reports it; TiledTerrain's P = 3 repeats the origin's chunks at the test anchor, and P = 5 does not
  (`OgbWorld-rationale.md` §12).

## 11. Presentation and the camera (task 16)

`src/present.rs` wraps the C ABI's task-16 functions (`OgbCapi-rationale.md` §12):
- **`PoseFrame`** is `ogb_pose_frame` with its flags as `bool`s; `Peer::present_into` copies the peer's array into the
  caller's `Vec` before it returns, because the next present rewrites it. Its element size is the bindgen struct's.
- **`HumanoidModel`** holds the body mesh as `&'static` slices of `[f32; 3]`, `[f32; 2]` and `[f32; 4]` arrays, read in
  place: the C ABI builds the model once and never frees it (G-02; `OgbCapi-guards.md` G-15). A null pointer is
  `InvalidArgument`. A host copies them into its own mesh once.
- **`Palette`** is the ten tints (linear RGBA) and the fifteen visualization colours (sRGB bytes), copied.
- **`CameraSettings`** is `ogb_camera_settings` with its three invert flags and the collision test as `bool`s, so the C
  refusal of a flag above 1 cannot be reached; `Default` is `ogb_camera_settings_init`. The fov axis stays a `u32`
  (`OGB_FOV_AXIS_HORIZONTAL` or `OGB_FOV_AXIS_SHORTER`); another value is the C side's `InvalidArgument`.
- **`CameraView`** is `ogb_camera_view` for `OGB_CAMERA_SOLO` and `OGB_CAMERA_SHARED`, with `mode: CameraMode`
  (`Solo`, `Shared`): `CameraView::from_raw` is `None` for `OGB_CAMERA_NONE` or an unknown mode, so `Peer::camera`
  returns `Ok(None)` while no local brawler is presented. `collided`, `reseeded` and `blending` are
  `OGB_CAMERA_COLLIDED`, `OGB_CAMERA_RESEEDED` and `OGB_CAMERA_BLENDING`.

## 12. The draw list (task 19)

`src/draw_list.rs` reads `ogb_present`'s views (`OgbPresent-rationale.md` §1) in place:
- **The element types** (`VizCommand`, `VizVertex`, `VizLine`, `VizArc`, `VizBatch`, `VizSphere`, `VizPoint`, `VizBox`,
  `TimedSphere`) are `#[repr(C)]` copies of the bindgen structs with public fields. `same_layout!` asserts at compile
  time that each has its bindgen struct's size, alignment and every field's offset, so a slice of one is a slice of the
  other. `VizOp::from_raw` maps an `OGB_VIZ_OP_*` value; an unknown one is `None`, for a later op.
- **`Peer::draw_list(&self) -> Result<DrawList<'_>>`** calls `ogb_peer_present` with the full struct and returns the ten
  slices, borrowed from the peer: `Peer::frame` takes `&mut self`, so no slice outlives the frame that rewrites the
  buffers, and `Peer` is not `Sync`, so no other thread frames it meanwhile. A null pointer or a zero count is an empty
  slice. `present_into` and `draw_list` share one private `raw_present`; each call is one `ogb_peer_present`.
- **Tests:** `draw_list`'s unit tests (op mapping, null views, the buffers read in place); `api.rs`'s authority case
  (an empty list, frame 0); `session.rs`'s client walk (a list with lines, its own brawler as owner, no overflow).

## 13. The HUD (task 37b)

`src/hud.rs` binds `ogb_hud_*` (`OgbHud-rationale.md` §1):
- **The element types** (`HudColor`, `HudCommand`, `HudRect`, `HudLine`, `HudText`) are `#[repr(C)]` copies of the
  bindgen structs, checked by `same_layout!` like the draw list's. `HudList<'a>` holds the slices and the text bytes;
  `text_of` returns a run's text, `draws` resolves the commands in order (`HudDraw`), and `compute_hash` is og-brawler's
  `hashOf` recomputed in Rust (`HudHash`, FNV-1a 64), which the tests compare with the library's.
- **The measure** is the `HudMeasure` trait (any `FnMut(&str, u32, f32) -> [f32; 2]` is one). `with_measure` passes a
  monomorphised `extern "C"` trampoline and a pointer to a stack frame that holds `&mut M`; the trampoline catches a
  panic, answers it and every later call of the build with NaN, which the library refuses (`OgbHud-guards.md` G-02),
  and the build returns `InvalidArgument`. No panic crosses the C frame.
- **`Hud`** owns an `ogb_hud` (`Drop` destroys it; not `Send`, `Sync` or `Clone`); `Hud::build(&mut self, &MatchHud,
  &mut M) -> Result<HudList<'_>>` borrows the list until the next build. A measure that panics or answers a
  non-finite or negative size refuses the build with `InvalidArgument` and leaves an empty list. `MatchHud` (with `ScoreboardHud`, `HudRow` and
  `ControlsHud`) and `HudSettings` take their defaults from `ogb_match_hud_init` and `ogb_hud_settings_init`.
- **`Peer::hud(&mut self, &HudSettings, &mut M) -> Result<HudList<'_>>`** builds the peer's own list (`OgbHud-rationale.md`
  §2): the scoreboard of the presented brawlers, and on a client its controls HUD, local-player notice and co-op hint;
  empty before the peer starts. `&mut self` keeps the list from outliving the next build.
- **`hud_string`** returns og-brawler's notice and hint texts.
- **Tests:** `hud.rs`'s unit tests (kind mapping; the Rust hash equals the library's on the one-player state; a panicking
  measure refuses after one call; the defaults).

## 14. Gameplay events and match commands (task 29)

`src/events.rs` binds `ogb_peer_poll_events` and `ogb_peer_command` (`OgbEvents-rationale.md` §1, `OgbCapi-rationale.md`
§16):
- **`Event`** is one record: `tick`, `kind` (`EventKind`: `RingoutDeath`, `Respawn`, `Hit`, or `Other(u32)` for a value
  this crate does not name), `sim_id`, `other_id`, `state` (`EventState`: `Predicted`, `Confirmed`, `NeverConfirmed` or
  `Other(u32)`), `was_predicted`, `observed_tick`, `local` and `world`. `Event::confirmed()` is what a host acts on.
  `EventKind::name` and `EventState::name` are the names the C ABI's `[OgbCapi.Event]` lines print.
- **`Peer::poll_events_into(&mut self, &mut Vec<Event>)`** appends every queued record, polling 64 at a time until the
  queue is empty; `Peer::poll_events` returns them in a new `Vec`.
- **`Command`** is `StartMatch`, `StopMatch`, `Spawn { connection }` or `Despawn { connection }`; `Peer::command` sends
  one, always for local index 0, and returns the C ABI's refusal as an `Error`. `Peer::connections` lists the
  authority's connections, the ids `Spawn` and `Despawn` take.
- **`PeerConfig::seat_primary_on_connect(bool)`** sets the config field of that name; commands need it off.
- **Tests:** `events.rs`'s unit tests (every field of a raw record; every kind and state, and an unknown value kept; a
  command fills the versioned struct).
