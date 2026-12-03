<!-- SPDX-License-Identifier: BUSL-1.1 -->
# The build: CMake, cargo and the development switch

For `cpp/CMakeLists.txt`, `cpp/cmake/OgbSourceMap.cmake`, `cpp/source_map.txt`, `crates/og-brawler-sys/build.rs`,
`Cargo.toml`, `rust-toolchain.toml` and `.cargo/config.toml`. The guards are in `OgbBuild-guards.md`.

<!-- lint-external-ref: Source/OGBrawlerUnreal/OGBuildIdentityUImpl.cpp -- og-brawler-unreal's file; that repository is not part of this tree -->
<!-- lint-external-ref: resolveBackendIdentity -- a function in og-brawler-unreal's OGBuildIdentityUImpl.cpp, outside this tree -->
<!-- lint-external-ref: OGBuildIdentityUImpl.h -- og-brawler-unreal's header, outside this tree -->
<!-- lint-external-ref: refusesBackendLogin -- a function in og-brawler-unreal's OGBuildIdentityUImpl.h, outside this tree -->
<!-- lint-external-ref: Jolt/Core/Core.h -- Jolt's own header under extern/og-simulation-jolt/ThirdParty, which the lint does not index -->
<!-- lint-external-ref: IRunCapture -- a hook in Unreal Engine's regenerated Catch2 copy, which this repository does not use -->
<!-- lint-external-ref: -DOGB_BUILD_TESTS=ON -- a CMake command-line definition of OGB_BUILD_TESTS, the option() in cpp/CMakeLists.txt; the lint does not index CMake files -->
<!-- lint-external-ref: EXCLUDE_FROM_ALL -- a keyword of CMake's add_subdirectory, used in cpp/CMakeLists.txt; the lint does not index CMake files -->
<!-- lint-external-ref: OGNET_CATCH2_DIR -- og-net's CMake cache variable, set in extern/og-net/CMakeLists.txt; the lint does not index CMake files -->
<!-- lint-external-ref: OG_SIMULATION_TESTS_DIR -- og-sim-host's CMake cache variable, set in extern/og-sim-session/og-sim-host/CMakeLists.txt; the lint does not index CMake files -->
<!-- lint-external-ref: add_compile_options(/fp:precise) -- a call of CMake's add_compile_options command in cpp/CMakeLists.txt; the lint does not index CMake files -->
<!-- lint-external-ref: JPH_DEBUG -- Jolt's preprocessor macro, defined in Jolt/Core/Core.h under extern/og-simulation-jolt/ThirdParty, which the lint does not index -->
<!-- lint-external-ref: CMAKE_ARCHIVE_OUTPUT_DIRECTORY -- CMake's built-in variable, set in cpp/CMakeLists.txt; the lint does not index CMake files -->
<!-- lint-external-ref: -DOGB_SOURCE_ROOT=… -- a CMake command-line definition of OGB_SOURCE_ROOT, the environment variable that cpp/cmake/OgbSourceMap.cmake reads and refuses as a cache variable; the lint does not index CMake files -->
<!-- lint-external-ref: OGB_CONFIGURED_SOURCE_ROOT -- an internal CMake cache variable, set in cpp/cmake/OgbSourceMap.cmake; the lint does not index CMake files -->
<!-- lint-external-ref: ogb_capi_tests -- a CMake target, the add_executable in cpp/CMakeLists.txt; the lint does not index CMake files -->
<!-- lint-external-ref: OGB_CATCH2_DIR -- a CMake cache variable, set in cpp/CMakeLists.txt; the lint does not index CMake files -->
<!-- lint-external-ref: ogb_drift_rig_matches_ubt -- a CTest test, the add_test in cpp/CMakeLists.txt; the lint does not index CMake files -->
<!-- lint-external-ref: OGBrawlerStdTests -- og-brawler-unreal's UBT test target (Source/OGBrawlerStdTests), outside this tree -->

## 1. Two ways in

- **CMake alone:** `cmake -S cpp -B cpp/build` and `cmake --build cpp/build --config Release`. Use Visual Studio's
  bundled CMake. Add `-DOGB_BUILD_TESTS=ON` for this repository's C++ tests (§7).
- **cargo:** `og-brawler-sys`'s build script drives the same `cpp/` project through the `cmake` crate, into
  `OUT_DIR/build`, then links the static libraries into the Rust crates. `cargo build -p standin` is a host game's path.

Both build `og_brawler_capi` and only what it links. Every library is added with `EXCLUDE_FROM_ALL`. Without it,
og-net's `tools/` executables (soak, fuzz with AddressSanitizer, shaper) and the header-check object libraries of
og-simulation, og-tickdriver, og-sim-net and og-sim-session would build too. Those belong to their own repositories'
checks.

## 2. Order and flags

They follow og-brawler-unreal's `Plugins/OGSimulation/standalone/CMakeLists.txt`:
- C++20;
- `/Zc:preprocessor /utf-8 /bigobj` on MSVC;
- `OG_STANDALONE_BUILD`;
- glm, og-simulation, og-tickdriver, og-simulation-jolt, og-net, then the og-sim-session repository's root
  `CMakeLists.txt` (og-sim-net and og-sim-session).

og-brawler's `OGBrawler/CMakeLists.txt` comes last. The standalone tree also adds og-simulation-tests; this one does not,
because those tests are that repository's own. The og-net and og-sim-session test switches (`OGNET_CATCH2_DIR`,
`OG_SIMULATION_TESTS_DIR`) stay empty, so their tests are not built.

## 3. Floating point and the instruction set (review m-4)

Unreal compiles every simulation module with `FPSemantics = FPSemanticsMode.Precise`, and no Build.cs sets
`MinCpuArchX64`. OGNet's Build.cs sets no `FPSemantics`. This build pins the same everywhere it can:
- `add_compile_options(/fp:precise)` for every target. The og libraries' own pattern applies elsewhere:
  `/fp:precise /clang:-ffp-contract=off` for clang-cl, `-ffp-contract=off` for other compilers.
- A configure check fails when `CMAKE_CXX_FLAGS` or a per-configuration variant holds `/arch:`, `/fp:fast`, `/fp:strict`,
  `/fp:contract`, `-march=`, `-mavx`, `-mfma` or `-ffast-math`.
- `OgbCapi.cpp` refuses to compile without `/fp:precise`, with `/arch`, with Jolt's AVX or FMA defines, or without
  `NDEBUG` or `OG_CHECKS_LIVE` (`OgbCapi-rationale.md` §9).

og-simulation's `CompilerControl.h` already refuses `/fp:fast` (`_M_FP_FAST`). `OgbCapi.cpp`'s checks come before every
include, so they fire first. They also catch `/fp:strict` and `/fp:contract`, which that header lets through.

**The Jolt backend fingerprint.** Unreal folds the Jolt determinism fingerprint into its build identity as a backend
token, `jolt:<16 hex digits>` (`Source/OGBrawlerUnreal/OGBuildIdentityUImpl.cpp`, `resolveBackendIdentity`).
- At login, a server refuses a client that presents no token or a different backend.
- It admits a different Jolt fingerprint with a Warning: an Android arm64 client always differs from a Win64 server
  (`OGBuildIdentityUImpl.h`, `refusesBackendLogin`).

`ogb_backend_token` computes the same token here, and both test suites
pin it to Unreal's value. Unreal's logs from 2026-11-26 to 2026-11-29 print `backend=jolt:da3fb8fcd6728b59`. The
fingerprint hashes Jolt's version, its build-configuration defines, the instruction set, the floating-point mode of the
step and a probe simulation's state. So the pin checks the flags across the two builds. A Jolt update or a deliberate
flag change moves it: update both tests (`cpp/tests/OgbCapiTest.cpp`, `crates/og-brawler-sys/tests/abi.rs`) from
Unreal's new log line. The C ABI folds the token into its world identity (`OgbCapi-rationale.md` §5).

## 4. Release only, and the CRT

- Rust's MSVC targets link the release CRT (`msvcrt`, `/MD`), even in a debug profile. A CMake Debug build of the C++
  would link the debug CRT and fail with LNK2038.
- Jolt's `JPH_DEBUG` follows `NDEBUG` (`Jolt/Core/Core.h`). It changes the layout of Jolt classes such as its body manager
  (og-sim-session's `og-sim-session/tests/README.md`, "Live checks"). Mixing the two is unsafe.

So `build.rs` always builds the `Release` configuration with `CMAKE_MSVC_RUNTIME_LIBRARY=MultiThreadedDLL`, and
`OgbCapi.cpp` refuses to compile without `NDEBUG`. Measured: the debug-profile `standin.exe` imports `VCRUNTIME140.dll` and
`MSVCP140.dll`, not their `D` variants.

**The cmake crate's flags.** With the Visual Studio generator, the `cmake` crate (0.1.58) sets `CMAKE_CXX_FLAGS` and
`CMAKE_CXX_FLAGS_RELEASE` from the cc crate's flags. That would drop CMake's `/O2 /Ob2 /DNDEBUG`. `build.rs` passes
`no_default_flags(true)` and defines both variables as CMake 3.31's own MSVC defaults:
- `CMAKE_CXX_FLAGS` = `/DWIN32 /D_WINDOWS /EHsc`;
- `CMAKE_CXX_FLAGS_RELEASE` = `/O2 /Ob2 /DNDEBUG`.

A manual `cmake -S cpp -B cpp/build` caches the same two values, so both ways in compile alike.

## 5. What `build.rs` links

- **Static:** `og_brawler_capi`, `og_brawler`, `og_net`, `og_simulation_jolt`, `og_jolt_physics`, `og_tickdriver`,
  `og_simulation`. glm, og-sim-net, og-sim-session and og-sim-host are header-only.
- **Windows system libraries:** `ws2_32` and `bcrypt`, which og-net's `CMakeLists.txt` links publicly for `og_net`
  (`psapi` is only for og-net's soak tool).

All archives land in `OUT_DIR/build/lib/Release` (`CMAKE_ARCHIVE_OUTPUT_DIRECTORY`). `build.rs` asserts that the
directory holds exactly the static list. A library the CMake build adds or drops fails the build until the list is
updated.

`og-brawler-sys` says `links = "og_brawler_capi"`, so only one crate in a dependency graph links it.

## 6. The development switch, `OGB_SOURCE_ROOT` (layout review M-5)

**The map.** `cpp/source_map.txt` names the seven repositories. Each line gives:
- the role: `lib` is compiled; `test` is not compiled by the library build. A tests build (`OGB_BUILD_TESTS`) compiles
  one og-brawler-tests file (§7);
- the path in this repository (`extern/<name>`);
- the path inside og-brawler-unreal;
- the expected `origin`.

CMake and `build.rs` both read it, so the paths live in one place. Both refuse a map that does not hold exactly the seven
names.

**Off (unset or empty).** Everything builds from `extern/`. Configure prints each repository's path, HEAD, `origin` and
whether its checkout is modified. A missing `lib` submodule is an error; a missing test repository is not, because a host
game's build needs none. A tests build needs og-brawler-tests and refuses to configure without it (§7).

**On.** The environment variable names og-brawler-unreal's root, and every repository comes from its og-brawler-unreal
path. The point is that one uncommitted product edit is built by both superprojects before the user commits it and moves
this repository's pins. The switch is all-or-nothing: there is no per-repository override. Configure refuses:
- a missing repository (all seven must be there);
- a path that is not a git checkout, or is a folder inside a larger checkout rather than a checkout's root;
- an `origin` other than the map's og-framework URL;
- a modified or untracked file in this repository's own `extern/<name>`. That edit would be silently ignored while the
  switch points elsewhere.

**Environment only.** `-DOGB_SOURCE_ROOT=…` is refused at configure. A cache variable would survive into later
configures without anyone setting it.

**A flip forces a fresh tree.**
- CMake records the root it was configured with (`OGB_CONFIGURED_SOURCE_ROOT`). It refuses to reconfigure the same tree
  with another one.
- `build.rs` keeps a stamp, `OUT_DIR/ogb_source_root.txt`. When the value differs, it deletes `OUT_DIR/build` (with a
  cargo warning) and builds from scratch.
- A flip therefore costs a cold C++ build: about 113 s on this host.

**What reruns the build script** (guards G-01, G-02):
- `rerun-if-env-changed` for `OGB_SOURCE_ROOT` and `CMAKE`;
- `rerun-if-changed` for every `lib` repository on the active side of the switch, for `cpp/` (including any manual
  `cpp/build*` tree, which only costs a no-op rerun) and for `include/`.

MSBuild then decides what to recompile.

**While someone else is building or editing og-brawler-unreal,** set the switch only for a configure, never for a
build: a build compiles that tree's working files as they stand.

## 7. Tests and Catch2 (layout review M-9)

`OGB_BUILD_TESTS` is OFF by default, and `build.rs` forces it OFF, so consumers never build tests.
- With it ON, `ogb_capi_tests` builds against `og_brawler_capi` and registers with CTest.
- `ogb_capi_tests` also compiles og-brawler-tests' `Source/OGBrawlerStdTests/Std/BrawlerDriftRigTest.cpp` (task 61b),
  with `WITH_LOW_LEVEL_TESTS=1`. It is the file Unreal's UBT compiles in `OGBrawlerStdTests`, so both builds step one
  rig. Its cases are hidden (`[.]`), so `[ogb]` does not run them.
- A second CTest test, `ogb_drift_rig_matches_ubt`, runs `[brawler_drift_hashes]` with `OGB_DRIFT_REFERENCE` set to
  `cpp/capi/tests/BrawlerDriftRigUbtHashes.txt`. That file holds UBT's per-tick hashes (the Jolt world and each brawler's
  synced state) for 1 200 ticks, at the origin and at the anchor (29 952, 0, 29 952). They were written by
  `OGBrawlerStdTests` (Development Win64, `/fp:precise`) with `OGB_DRIFT_HASHES`. The test fails and names the first
  tick that differs.
- Without `OGB_DRIFT_REFERENCE` the case compares nothing and passes. So the variable is set inside the test's own command
  (`cmake -E env`), not in a separate test property that an edit could drop on its own.
- The reference comes from UBT, never from this build. When a pin move changes how the brawler or Jolt steps, record
  it again under UBT and copy it here in the same change. A difference that only this build shows is a cross-build
  divergence.
- Catch2 v3.4.0's amalgamated files are vendored in `third_party/catch2`, under BSL-1.0, from the upstream tag's
  `extras/`.
- UE's `ThirdParty/Catch2/v3.4.0` copy is a different, regenerated amalgamation (it adds an `IRunCapture` hook), so this
  repository does not use it.
- `OGB_CATCH2_DIR` overrides the folder.

With the tests off and `OGB_CATCH2_DIR` unset, no Unreal path enters the CMake cache.

## 8. cargo settings

- **`rust-toolchain.toml`** pins `1.100.1`, the stable release installed on 2026-11-29, with clippy and rustfmt. rustup
  installs that toolchain beside `stable` on first use.
- **`.cargo/config.toml`:**
  - `build.target-dir = "target"` resolves against the repository root, so every member and every tool run inside the
    repository shares one target directory.
  - `[env] CMAKE` names Visual Studio 2022 Community's bundled `cmake.exe`. It does not override a `CMAKE` already set in
    the environment.
  - When the configured file does not exist (another Visual Studio edition), `build.rs` asks `vswhere` for the latest
    installation's bundled CMake, then falls back to `cmake` on `PATH`. It prints a cargo warning either way.
  - `env::set_var` is `unsafe` in edition 2024; a build script is single-threaded, so nothing reads the environment
    concurrently.
- **The workspace:** resolver 3, edition 2024, `publish = false`, BUSL-1.1 except `crates/og-terrain` (MPL-2.0). Only
  `bevy_og_brawler` and `standin` depend on Bevy (task 6, `BevyOgBrawler-rationale.md` §1), and since task 37b on
  `bevy_egui` `=0.42.0`, the release for Bevy 0.19 (`BevyOgBrawler-rationale.md` §14).

## 9. Costs on this host (2026-11-29; 12–13 GB of RAM free)

| Build | Time | Disk |
|---|---|---|
| `cmake --build cpp/build --config Release`, cold | 130–132 s | `cpp/build` 30 MB |
| the same, warm | 1 s | |
| `cpp/build-tests` (tests ON), cold | 135–136 s | 40 MB |
| `cargo build --workspace`, cold (C++ included) | 113–116 s | `target/` 110 MB with clippy's tree |
| `cargo build --workspace`, warm | 0.02–0.03 s | |
| `cargo clippy --workspace --all-targets` | 111–113 s | its own C++ tree, 30 MB |
| a flip of `OGB_SOURCE_ROOT` (`cargo build -p standin`) | 112–123 s | |

Clippy runs the build script under a different fingerprint, so it gets its own `OUT_DIR` and a second C++ build. The two
figures per row come from two clean runs.
