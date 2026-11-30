<!-- SPDX-License-Identifier: BUSL-1.1 -->
# The Rust crates and the stand-in app (scaffold)

For `crates/og-brawler-sys`, `crates/og-brawler` and `apps/standin`. `crates/og-terrain` (MPL-2.0, task 7) holds the
terrain-provider contract and its three stand-in providers, with no dependency; its own document is
`docs/TerrainProviderContract.md`. `crates/bevy_og_brawler` stays an empty stub until task 6.

## 1. og-brawler-sys

- **The bindings are written by hand for now:** `ogb_abi_version`, `ogb_backend_token` and the `OGB_ABI_VERSION`
  constant. Task 5 replaces them with `src/bindings.rs`, which bindgen generates with Visual Studio's libclang and the
  repository keeps, so a normal `cargo build` needs no libclang (design D2).
- **The build script** builds `cpp/` and links it (`OgbBuild-rationale.md` §4–§6).

## 2. The test, `tests/abi.rs`

- `abi_version_is_the_expected_one` calls `ogb_abi_version()` and asserts it against a literal expected value, 0. It
  also asserts that the value equals the crate's `OGB_ABI_VERSION`.
- `backend_token_is_unreals_jolt_token` asserts that the token equals Unreal's and that the returned length matches.

Both run through the Rust link of the C++ libraries, so a link or CRT mismatch fails them. Seen failing: an expected
version of 1, and an expected token of `jolt:0000000000000000`.

## 3. og-brawler

The safe crate. Each public item carries a one-line `///` summary (D10); the rationale lives here.

**The two `unsafe` blocks:** each hands the C function a pointer to a 64-byte local buffer and that buffer's length. The C
side writes at most `capacity` bytes, NUL included, and the token is 21 bytes. `CStr::from_ptr` therefore always finds a
NUL inside the buffer.

## 4. standin

It prints the ABI version and the backend token. Today it exists so that `cargo build -p standin`, the host game's path,
compiles and links the whole C++ set into an executable. In the debug profile that link uses the release CRT
(`OgbBuild-rationale.md` §4). Task 6 grows it into the headless stand-in.
