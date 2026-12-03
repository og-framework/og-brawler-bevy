<!-- SPDX-License-Identifier: BUSL-1.1 -->
# The draw list's guards

Prohibitions for `cpp/capi/OgbPresent.h`. Each has a tag at its site. Ids are never reused. The rationale is
`OgbPresent-rationale.md`.

## G-01 — every buffer is reserved at construction, to the draw list's capacity

- **Site:** `cpp/capi/OgbPresent.h`, `BasicPeerViz`'s constructor, the `reserve` calls.
- **Prohibition:** do not drop a `reserve`, reserve less than the capacity the draw list was built with, or replace a
  buffer's `clear` with anything that frees its storage (a shrink to fit, a fresh vector, a swap with an empty one).
- **Consequence:** the draw list refuses a command that does not fit, so no frame copies more than the capacity into the
  ABI buffers. A buffer reserved to that capacity never grows, so the frame thread allocates nothing in the draw list or
  the ABI buffers after construction. A buffer that is not reserved grows on the first frames that draw more than it
  holds, which is the allocation task 19 forbids.
- **Seen failing:** with `m_vertices.reserve` removed, `OgbPresent.TheDrawListAndTheAbiBuffersAllocateNothingAfterConstruction`
  counts allocations in the first frame.

## G-02 — the timed spheres age at the start of a frame, by the frame before's delta

- **Site:** `cpp/capi/OgbPresent.h`, `BasicPeerViz::begin`, the `advance` call.
- **Prohibition:** do not move the `advance` into `end`, after `collect`, or age the timed spheres by this frame's delta
  before they are published.
- **Consequence:** `collect` keeps a sphere drawn with a positive lifetime at that lifetime. Aged in the same frame, it
  reaches the host with its lifetime less one frame, and a sphere whose lifetime is shorter than the frame never reaches
  it at all.
- **Seen failing:** with the `advance` moved after `collect` in `end`,
  `OgbPresent.TheDrawListAndTheAbiBuffersAllocateNothingAfterConstruction` finds a fresh sphere whose remaining seconds are
  below the lifetime it was drawn with.

## §R — Retired ids

None.
