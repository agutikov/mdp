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

## Proposed model (to confirm with the owner, O-021)

- **Block (payload) size** ∈ {1 KiB, 4 KiB, 8 KiB}, a power of two, pure data;
  MTU follows: 1 KiB → MTU 1500, 4/8 KiB → MTU 9000 (header goes in its own iovec,
  so a 1 KiB payload + 20 B header + IP/UDP fits 1500, 8 KiB + header fits 9000).
- `max_message_size` is derived: `block × max_blocks`; `max_blocks` is **the open
  point** — the owner's numbers (8 MiB … 512 MiB) are 8192 blocks of 1 KiB but
  65536 blocks of 8 KiB; ledger default 65536 (64 MiB with 1 KiB, 512 MiB with
  8 KiB), lower values configurable.
- `min_packet_size` removed (block count bound = `max_message_size/block`).
- The last block is not padded: block size is a per-instance constant, the
  receiver derives the block count from the message size, and the final block's
  length from the remainder (the header's size field already carries it).
- `max_reassembly_bytes` default derived (a multiple of `max_message_size`).

## Work

Config keys and docs (generated, `--check`), wire/validation updated (padding
rule changes: wire change, listed), tests of the size grid on the new model
(1/4/8 KiB blocks × sizes from 1 B to max), property tests unchanged in shape,
`mdp_peer` size options validated against it. Behavioural invariance:
delivered bytes identical across the three block sizes.

## Exit criteria

Gate + heavy green; no removed option referenced in docs; owner's ruling recorded
as a decision (Q-…).
