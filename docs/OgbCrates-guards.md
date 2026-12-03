<!-- SPDX-License-Identifier: BUSL-1.1 -->
# The Rust crates' guards

Prohibitions for `crates/og-brawler/src/log_sink.rs` and `crates/og-brawler/src/present.rs`. Each has a tag at its site.
Ids are never reused.

## G-01 — the C log callback never blocks and never calls the logger

- **Site:** `crates/og-brawler/src/log_sink.rs`, `forward_line`, the `try_send` into the channel.
- **Prohibition:** do not replace `try_send` with a blocking `send`, do not call `log::log!` (or any logger, file or lock)
  from `forward_line`, and do not make it wait for anything.
- **Consequence:** `forward_line` runs on whichever C++ thread wrote the line: the authority's runner, a client's step
  workers, og-net's I/O thread, or the frame thread inside an `ogb_peer_*` call. It runs under the ABI's sink mutex
  (`OgbCapi-rationale.md` §7), so every other C++ thread that logs waits behind it. A blocking `send` on a full channel
  waits for a drain that only the frame thread does; when the frame thread is itself the caller, or is waiting on a
  thread that is, the process deadlocks. A logger called there runs on the runner or the I/O thread, and stalls the step
  or the socket for as long as it writes.
- **What breaks if it moves:** the callback must stay a copy of the line plus a non-blocking push. A full channel drops
  the line and counts it (`log_lines_dropped`); the next drain reports the count (`OgbCrates-rationale.md` §5).

## G-02 — the model's slices are `'static` only because the C ABI's model is

- **Site:** `crates/og-brawler/src/present.rs`, `humanoid_model`, the `unsafe` block of `slice::from_raw_parts`.
- **Prohibition:** do not give a slice built from an ABI pointer a lifetime longer than the ABI promises. Here it is
  `'static` because `ogb_humanoid_model` points into a model the C ABI builds once and never frees
  (`OgbCapi-guards.md` G-15). Do not copy this pattern to `ogb_peer_present`'s pose frames: their array is the peer's and
  is rewritten by its next present, so `Peer::present_into` copies them out at once.
- **Consequence:** a slice that outlives its storage reads freed memory, in safe code, with no error.
- **What breaks if it moves:** if the C ABI ever rebuilds or frees the model, `HumanoidModel` must copy its arrays (or
  borrow from a value that owns them) instead of holding `&'static` slices.
