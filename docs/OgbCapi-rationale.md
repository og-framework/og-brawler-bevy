<!-- SPDX-License-Identifier: BUSL-1.1 -->
# The C ABI stub: `og_brawler.h`, `og_brawler_capi` and its C++ test

For `include/og_brawler.h`, `cpp/capi/OgbCapi.cpp` and `cpp/tests/OgbCapiTest.cpp`.

<!-- lint-external-ref: stdint.h -- the C standard library header, not a file of this tree -->

## 1. What version 0 holds today

Task 2 scaffolds the ABI; task 4 fixes the version 0 surface (design §5). Two functions exist:
- **`ogb_abi_version()`** returns `OGB_ABI_VERSION`, which is 0. A `static_assert` in `OgbCapi.cpp` keeps the macro at 0
  until task 4 changes the surface.
- **`ogb_backend_token(out, capacity)`** writes the physics backend token, `jolt:<16 hex digits>`, the same string
  Unreal's build identity prints (`OgbBuild-rationale.md` §3). Its contract follows `snprintf`:
  - it returns the token's full length;
  - it writes at most `capacity - 1` characters plus a terminating NUL;
  - `out` may be null when `capacity` is 0.
  - The token is computed once per process: it acquires `JoltRuntime` with no logger, runs Jolt's determinism
    fingerprint and releases the runtime.

Task 4 may respell the function when it folds the token into the ABI's build identity.

The header is plain C (`stdint.h`, `extern "C"`), so it serves Rust today and any later caller (Godot GDExtension, C#).

## 2. Why the stub already includes `OGSimSession/SessionRuntime.h`

The ABI builds on og-sim-session's `SessionRuntime` (task 4). og-sim-session and og-sim-net are header-only, so nothing
in this build would compile their headers without this include, and the development switch's check could not reach them.
The switch's check is a scratch edit to an og-sim-session header that must break the build (`OgbBuild-rationale.md`
§6). With the include, `og_brawler_capi` compiles `SessionRuntime.h` and the og-sim-net and og-net headers it includes,
under this build's flags.

## 3. The compile-time checks

Before any include, `OgbCapi.cpp` refuses to compile:
- **without `/fp:precise`** on MSVC, or with `/fp:fast`, `/fp:strict` or `/fp:contract`. Unreal's simulation modules
  compile with `FPSemantics = FPSemanticsMode.Precise`.
- **with `/arch`:** `__AVX__`, `__AVX2__` or `__AVX512F__` is defined. No Unreal module sets `MinCpuArchX64`.
- **without `NDEBUG`.** Jolt's layouts follow it, and Rust links the release CRT (`OgbBuild-rationale.md` §4).

After the Jolt includes, it also refuses Jolt's `JPH_USE_AVX`, `JPH_USE_AVX2`, `JPH_USE_AVX512` or `JPH_USE_FMADD`. Each
check has been seen failing with its own message: build `og_brawler_capi` with the flag or define it refuses.

## 4. Exceptions and warnings

- **Exceptions:** the library compiles with `/GR- /EHs-c- /wd4577` and `_HAS_EXCEPTIONS=0`, the combination the og
  repositories' header-check targets use. So no C++ exception can cross the C boundary (design D2). Without
  `_HAS_EXCEPTIONS=0`, `<ostream>` warns C4530 under `/EHs-c-`.
- **Warnings:** the library builds at the compiler's default warning level, as the og libraries do. `/W4` here
  reported warnings inside og-simulation's headers (C4267 in `SimulationTimeContext.h`, C4324 in `Mailbox.h`), which this
  repository cannot fix.

## 5. The C++ test

`ogb_capi_tests` (Catch2, tag `[ogb]`, only with `OGB_BUILD_TESTS=ON`) checks three things:
- the ABI version is 0;
- the backend token equals Unreal's `jolt:da3fb8fcd6728b59`;
- the token truncates to the given capacity with a NUL and reports its full length (21) even for a null buffer.

The Rust test in `og-brawler-sys` checks the first two through the Rust link (`OgbCrates-rationale.md` §2).
