<!-- SPDX-License-Identifier: BUSL-1.1 -->
# og-brawler-bevy

The Bevy superproject for og-brawler: the brawler's deterministic, server-authoritative simulation (og-framework, C++),
behind a plain C ABI, driven from Rust and Bevy. **Status: scaffold.** The C ABI holds `ogb_abi_version()` and
`ogb_backend_token()`, the crates are stubs, and the stand-in app prints the ABI version and the Jolt backend token.

## Layout

| Path | What |
|---|---|
| `extern/og-simulation` | og-framework/og-simulation (MPL-2.0): the simulation core, og-tickdriver, glm |
| `extern/og-simulation-jolt` | og-framework/og-simulation-jolt (MPL-2.0): the Jolt backend |
| `extern/og-net` | og-framework/og-net (MPL-2.0): the transport |
| `extern/og-sim-session` | og-framework/og-sim-session (MPL-2.0): og-sim-net and og-sim-session |
| `extern/og-brawler` | og-framework/og-brawler (BUSL-1.1): the brawler game |
| `extern/og-simulation-tests`, `extern/og-brawler-tests` | the shared test repositories (not built here) |
| `include/og_brawler.h` | the C ABI |
| `cpp/` | the CMake project: the libraries above plus `og_brawler_capi` (`cpp/capi/`) and its C++ tests (`cpp/tests/`) |
| `crates/og-brawler-sys` | the raw Rust bindings; its build script builds `cpp/` |
| `crates/og-brawler` | the safe Rust API |
| `crates/og-terrain` | the terrain-provider contract (MPL-2.0; task 7) |
| `crates/bevy_og_brawler` | the Bevy plugin (task 6) |
| `apps/standin` | the stand-in app |
| `third_party/catch2` | Catch2 v3.4.0, amalgamated (BSL-1.0), for the C++ tests only |
| `docs/` | the rationale and guards documents |

## Build it (the path for someone outside og-brawler-unreal)

You need Windows, Visual Studio 2022 with the "Desktop development with C++" workload (its bundled CMake is used), and Rust.

1. Clone with the submodules:
   ```
   git clone --recurse-submodules https://github.com/og-framework/og-brawler-bevy.git
   ```
   **Known gap:** og-net is a private repository on GitHub today, so a clone by someone without access to it stops at
   `extern/og-net`.
2. Install Rust with [rustup](https://rustup.rs) (`x86_64-pc-windows-msvc`). `rust-toolchain.toml` pins the version;
   rustup fetches it on the first build.
3. Build and run:
   ```
   cargo build -p standin
   target\debug\standin.exe
   ```

The build compiles the C++ libraries (about two minutes cold) and links them into the app. It needs no Unreal Engine, no
libclang and no test repositories. If your Visual Studio is not the Community edition at its default path, the build
finds its CMake with `vswhere`, or you can set the `CMAKE` environment variable to a `cmake.exe`.

## Build the C++ alone, and the tests

```
cmake -S cpp -B cpp/build
cmake --build cpp/build --config Release
cmake -S cpp -B cpp/build-tests -DOGB_BUILD_TESTS=ON
cmake --build cpp/build-tests --config Release
ctest --test-dir cpp/build-tests -C Release
cargo test -p og-brawler-sys
```

The C++ builds as `Release` only (`docs/OgbBuild-rationale.md` §4).

## Developing against og-brawler-unreal: `OGB_SOURCE_ROOT`

The shared repositories are committed from og-brawler-unreal's checkouts. To build an uncommitted edit there before it is
committed and this repository's pins move, set the environment variable `OGB_SOURCE_ROOT` to og-brawler-unreal's root,
for example `C:\dev\og-brawler-unreal`. The build then takes all seven repositories from that tree (`cpp/source_map.txt`)
and prints each one's path, HEAD and origin. Unset it to go back to `extern/`. Each flip rebuilds the C++ from scratch.
The rules and refusals are in `docs/OgbBuild-rationale.md` §6.

## Licences

BUSL-1.1, except `crates/og-terrain` (MPL-2.0) and `third_party/catch2` (BSL-1.0); see `LICENSE`. The submodules carry
their own licences. Contribution rules: `CONTRIBUTING.md`.
