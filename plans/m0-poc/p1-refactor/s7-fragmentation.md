# P1-S7 — Messages larger than one packet

**Goal.** Fragmentation and reassembly up to `max_message_size`, reliable per
block, with bounded reassembly memory. Uses the existing `MULTIPART` flag and
`multipart_msg_block_seq_num` ([Q-001](../../decisions/Q-001-preserve-design.md)).

## Design (note with worked examples first, as in S6)

- Packet payload = `max_packet_size` − header; message of `n` bytes → `ceil(n/p)`
  blocks; each block is a packet with the message id, block seq and total
  `msg_size_bytes`.
- **Confirmation for multi-packet messages** (from the owner's protocol notes in
  `peer.txt`): entry = id, message size, bitmap of received blocks, complete flag
  when all present. A bitmap for large messages exceeds one datagram, so the
  entry is a window `(first_block, count, bits)`; several entries cover one
  message. Worked example for 4 MiB at 1500 MTU, with sizes computed in the note.
- **Sender**: per-block retransmission (selective: only blocks absent from the
  latest bitmap, after their own timeout); the message is pending until every
  block is confirmed; watermark rule from S6 unchanged (message-level). Packets
  are emitted FIFO across messages within the per-round budget
  (`messages_capacity` of the original), so one huge message cannot starve
  confirmations — control packets go first, as today.
- **Receiver**: per-peer `id → {buffer, bitmap, count, first_seen}`; a block for
  an unknown id starts reassembly if limits allow; duplicate block ignored and
  re-confirmed; completion → same dedup/delivery path as single-packet messages;
  incomplete messages garbage-collected after `reassembly_timeout`
  (state released; sender's retransmission re-creates it if still alive).
  Limits: `max_incomplete_messages`, `max_reassembly_bytes` — over-limit blocks
  dropped **unconfirmed**.
- Sizes from the wire are validated against limits before allocation
  (F-005 class): a message size above `max_message_size` is dropped and counted;
  nothing is allocated from an unvalidated size.
- Single-packet messages are the special case `n ≤ p` (no flag, no bitmap): the
  S6 path is unchanged.

## Tests

- Unit: block arithmetic at boundaries (0, 1, p−1, p, p+1, k·p, max); bitmap
  window encode/decode; reassembly with every permutation of up to 6 blocks.
- Property: S6 properties extended with multi-block messages; additionally
  delivered bytes equal sent bytes (hash), and reassembly memory ≤ configured
  limit at all times.
- Integration: sizes 64 B … 4 MiB (the P3 matrix, plus `max_message_size` edge),
  MTU 576/1500/9000 where the loopback allows (`ip link` change is a command
  for the owner; tests use `max_packet_size` config instead), loss 0–30 %.
- Invariance: the same message set sent with `max_packet_size` = 576, 1500 and
  9000 delivers identical bytes; as one message vs split by the application
  into smaller messages delivers identical concatenation per peer.

## Exit criteria

Tests in the gate; F-004 disposition; limits demonstrated: a flood of
incomplete messages stays at the configured bound and recovers.

## Sweeps after the last edit

Property tests (fresh + pinned seeds), integration size × loss grid,
sanitizers, S2 scenario.
