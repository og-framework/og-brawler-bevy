<!-- SPDX-License-Identifier: BUSL-1.1 -->
# The build's guards

Prohibitions for `crates/og-brawler-sys/build.rs`. Each has a tag at its site. Ids are never reused.

<!-- lint-external-ref: println! -- Rust std's printing macro, called in crates/og-brawler-sys/build.rs; std's macros are not declared in this tree -->

## G-01 — keep the `rerun-if-changed` line for each source directory

- **Site:** `crates/og-brawler-sys/build.rs`, the `println!` inside the loop over the source map's `lib` entries.
- **Prohibition:** do not delete it, and do not move it out of that loop.
- **Consequence:** cargo then reruns the build script only when the package itself, `cpp/`, `include/` or the
  environment variables change. An edit in a library's checkout (under `extern/`, or under `OGB_SOURCE_ROOT` while the
  switch is set) is not rebuilt, and the build stays green on stale C++.
- **Seen failing:** with the line deleted and the switch set, a scratch `#error` appended to
  `og-sim-session/OGSimSession/SessionRuntime.h` under `OGB_SOURCE_ROOT` left `cargo build -p standin` green in
  0.01 s. With the line restored, the same build failed on that `#error`.
- **What breaks if it moves:** the loop decides which directories are watched, from the active side of the switch. A
  copy outside it would watch the wrong tree after a flip.

## G-02 — keep `rerun-if-env-changed=OGB_SOURCE_ROOT`

- **Site:** `crates/og-brawler-sys/build.rs`, the first `println!` of `main`'s rerun block.
- **Prohibition:** do not delete it.
- **Consequence:** flipping the switch no longer reruns the build script. The build keeps linking the libraries of the
  previous side, and the flip's fresh-tree deletion never runs.
- **Seen failing:** with the line deleted, `cargo build -p standin` with the switch unset finished in 0.09 s.
  The stamp in `OUT_DIR` still named the previous `OGB_SOURCE_ROOT`, and no flip warning was printed. With the line
  restored, the flip warning appeared and the tree was rebuilt from `extern/`.
- **What breaks if it moves:** nothing, as long as it stays in `main` and runs before the CMake build.
