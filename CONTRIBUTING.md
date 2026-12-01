<!-- SPDX-License-Identifier: BUSL-1.1 -->
# Contributing to og-brawler-bevy

## Licences and SPDX headers

Every source file starts with an `SPDX-License-Identifier` line: `//` in C, C++ and Rust, `#` in CMake, TOML and text
files, `<!-- -->` in Markdown. A C or C++ header puts `#pragma once` first. The header is authoritative for its file.

| Path | Licence |
|---|---|
| everything not listed below | **BUSL-1.1** (`LICENSE`, `LICENSES/BUSL-1.1.txt`) |
| `crates/og-terrain/`, `docs/TerrainProviderContract.md`, `docs/WorldPorting.md` | **MPL-2.0** (`LICENSES/MPL-2.0.txt`) |
| `third_party/catch2/` | **BSL-1.0** (Catch2's own files, unchanged; `LICENSES/BSL-1.0.txt`) |
| `extern/*` | each submodule's own: og-simulation, og-simulation-jolt, og-net, og-sim-session and og-simulation-tests are MPL-2.0; og-brawler and og-brawler-tests are BUSL-1.1 |

- No code moves across the BUSL/MPL line without the licensor's ruling.
- `crates/og-terrain` must stay free of BUSL dependencies: it depends on no other crate of this repository.
- Contributions to BUSL-1.1 files fall under og-framework's Individual Contributor License Agreement, as in og-brawler
  (inbound licence = the file's SPDX identifier).
- Contributions to MPL-2.0 files are inbound = outbound MPL-2.0.

## Where a change goes

- **The shared libraries** (`extern/*`) are not edited here. Change them in og-brawler-unreal's checkouts and commit them
  there. This repository's pins then move to those commits.
- To build such an uncommitted edit here first, set `OGB_SOURCE_ROOT` (README, "Developing against og-brawler-unreal";
  `docs/OgbBuild-rationale.md` §6).
- The build refuses a modified `extern/<name>` while the switch is set, because that edit would be silently ignored.
- **This repository's own code** is `include/`, `cpp/`, `crates/`, `apps/`, `docs/` and the build files.

## The comment rule

This is this repository's own copy of the og-framework rule's summary.

**A source file holds four things: the licence header, a docs pointer, code, and one-line tags. Nothing that explains.**
```
// SPDX-License-Identifier: BUSL-1.1
// docs/OgbBuild-rationale.md · docs/OgbBuild-guards.md
```

1. **First ask the compiler.** If a `static_assert`, an `#error`, an `OG_CHECK`, a build-script `assert!`, a CMake
   `FATAL_ERROR` or a type can make the mistake impossible, do that and write no comment and no doc entry. Answer the
   question by compiling, not by reasoning, and watch the check fail once.
2. **A prohibition** (its absence would cause a wrong edit) gets an entry in `docs/<File>-guards.md` with a stable id, and
   a one-line tag exactly where the wrong edit would be typed:
   ```
   // ⛔G-01  docs/OgbBuild-guards.md
   ```
   The entry gives the prohibition, its consequence and what breaks if it moves. Ids are never reused.
3. **A derivation** that a reader needs in order to change one expression correctly gets a section in
   `docs/<File>-rationale.md` whose heading ends with its id, and a tag on that expression: `// ∴D-01
   docs/<File>-rationale.md`. Keep the bar high: more `D` tags than `G` tags means it has dropped.
4. **Everything else** goes to `docs/<File>-rationale.md`, with no tag.

Rules for every tag:
- One tag per site.
- A tag carries an id and a path, never words.
- Never half-convert a file: a tag in a file without its docs dangles.
- What may stay in source besides tags: `static_assert`, `#error` and `OG_CHECK` messages, log strings,
  `} // namespace X`, and `/*paramName*/` at a positional call.
- Verify every sentence before you move it into a doc. A false sentence is read less often in a doc, so it stays wrong
  longer.
- A doc may cover several files of one unit, such as the three docs in `docs/`. Each file's pointer names the doc that
  covers it.

**Rust specifics:**
- A public item of `og-brawler` and `bevy_og_brawler` carries a one-line `///` summary and nothing more. The rationale goes
  in `docs/`.
- Every crate change passes `cargo clippy --workspace --all-targets -- -D warnings` and `cargo fmt --all --check`.

## Checks before a pull request

```
cargo build --workspace
cargo test --workspace
cargo clippy --workspace --all-targets -- -D warnings
cargo fmt --all --check
cmake -S cpp -B cpp/build-tests -DOGB_BUILD_TESTS=ON
cmake --build cpp/build-tests --config Release
ctest --test-dir cpp/build-tests -C Release
```

**The comment-rule lints** (`guard_tag_lint.ps1`, `doc_anchor_lint.ps1`) are not part of this repository. They are
maintained in og-brawler-unreal's `tools/lint/`. A reviewer runs them against this tree with `-RepoRoot` and this
repository's folders. Pass the arrays through `-Command`, because `pwsh -File` turns `a,b` into one string:
```
pwsh -NoProfile -Command "& '<og-brawler-unreal>\tools\lint\guard_tag_lint.ps1' -RepoRoot 'C:\dev\og-brawler-bevy' -SourceRoots @('include','cpp','crates','apps') -DocDirs @('docs') -SourceExtensions @('.h','.cpp','.rs')"
pwsh -NoProfile -Command "& '<og-brawler-unreal>\tools\lint\doc_anchor_lint.ps1' -RepoRoot 'C:\dev\og-brawler-bevy' -DefaultDocDirs @('docs') -ScanRoots @('include','cpp','crates','apps','docs','extern') -ExternalNamespaces @('std','core','env','CStr') -RustStrict"
```
`-RustStrict` also checks snake_case and SCREAMING_SNAKE names, `name!` macros and `.rs` paths. A doc that names
something outside the lint's index (a CMake variable, an environment variable, a std or Bevy item) declares it with
`<!-- lint-external-ref: TOKEN -- what it is and where it is defined -->`.

## Issues and pull requests

Open an issue first for a non-trivial change. Keep a pull request to one logical change. Report bugs with a minimal
reproduction and the compiler, CMake and Rust versions.
