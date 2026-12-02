# P1a-A4 — Block, packet and message size model (R-16, O-021)

**Goal.** Replace independent `min_packet_size`, `max_packet_size`,
`max_message_size` knobs by a small model the owner described.

## Today (for the record)

`max_packet_size` is the whole datagram (header 20 B + payload; default 1472), so
the payload per block is `max_packet_size − 20` — not a round number — and the
last block of a large message is zero-padded to full size. `min_packet_size` only
bounds the block count a sender can make the receiver allocate (smallest
acceptable datagram for a block). `max_message_size` is independent (default
16 MiB) and `max_reassembly_bytes` must be ≥ it.

## Model (owner's rule, applied)

The receiver posts identical receive buffers before it knows whether a datagram
is data or confirmation, so a confirmation must fit the same buffer as a data
packet: `20 + block` bytes. A message's whole block bitmap must fit one
confirmation. That bounds the message size.

- **Block (payload) size** per instance ∈ {1 KiB, 4 KiB, 8 KiB}; the packet is
  always `20 + block`. `max_packet_size` and `min_packet_size` are removed. The
  MTU only has to be ≥ `20 + block + 28`: 1 KiB fits MTU 1500; 4 KiB (4144 B on
  the wire) and 8 KiB (8240 B) need MTU 9000. Both peers must use the same block
  size (documented; the protocol does not negotiate it).
- **Confirmation entry for incomplete messages:** id word, then the bitmap from
  block 0 over all `ceil(n / block)` blocks (no first/count words: both ends
  know `n` from the header). Overhead in the datagram: header 20 + watermark 8 +
  id 8, so bitmap bytes = `block − 16` (amended by P1a-A3b: the incarnation word
  adds 8, so `block − 24`, see the table). Multi-window reports are removed; a
  datagram may carry several entries when they fit.
- **`max_message_size` is derived** = `8 × (block − 24) × block` (as amended by
  [P1a-A3b](a3b-incarnation.md), Q-008; A4 first built `block − 16`):

| Block | Bitmap | Max blocks | Max message size |
| --- | --- | --- | --- |
| 1 KiB | 1000 B | 8 000 | 7.8 MiB |
| 4 KiB | 4072 B | 32 576 | 127.2 MiB |
| 8 KiB | 8168 B | 65 344 | 510.5 MiB |

  (the owner's 8 / 128 / 512 MiB); a lower configured limit is allowed.
- The last block is not padded: block size is a per-instance constant; the
  receiver derives the block count and the final block's length from the message
  size in the header.
- `max_reassembly_bytes` default derived (a multiple of `max_message_size`).
- Wire changes to list in `../p1-refactor/wire-changes.md`: padding removed,
  block-window entry replaced by whole-message bitmap, packet size fixed by block.

## Work

Config keys and docs (generated, `--check`), wire/validation updated (padding
rule changes: wire change, listed), tests of the size grid on the new model
(1/4/8 KiB blocks × sizes from 1 B to max), property tests unchanged in shape,
`mdp_peer` size options validated against it. Behavioural invariance:
delivered bytes identical across the three block sizes.

## Exit criteria

Gate + heavy green; no removed option referenced in docs; owner's ruling recorded
as a decision (Q-…).

## Result

- Ruling recorded as [Q-007](../../decisions/Q-007-size-model.md); O-021 marked
  ruled in the ledger; wire changes listed in
  [../p1-refactor/wire-changes.md](../p1-refactor/wire-changes.md); the
  fragmentation design note follows the model.
- Library: `block_size` (1/4/8 KiB), `max_message_size` and
  `max_reassembly_bytes` default to 0 = derived (the most the block size
  carries; four times that), `max_packet_size` / `min_packet_size` removed;
  `wire::parse` takes the block size; the receiver window reports the whole
  bitmap as one entry; the last block is not padded.
- A blocks entry has no length field (the owner's "no first/count words"): the
  reader sizes it from the message it sent. A blocks entry for a message that is
  not pending ends the reading of that datagram (counted in
  `confirmations_ignored`); the writer puts one-word entries first. Owner's
  call, see the report.
- Tests: `tests/test_size_model.cc` (1/4/8 KiB blocks, sizes around block
  boundaries up to the 1 KiB maximum, the maximum + 1 refused, the confirmation of a
  maximum-size message exactly `20 + block` bytes, delivered bytes identical
  across block sizes; `--heavy` adds the maximum at 4 and 8 KiB),
  `tests/test_blocks.cc` (exact-fit and arithmetic), grid in `tests/test_large.cc`,
  invariance in `tests/test_large_invariance.cc`, `tests/peer/run_peer_tests.py`
  (`--block-size`, refusals).
