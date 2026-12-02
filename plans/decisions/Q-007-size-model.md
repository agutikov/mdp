# Q-007 — Block, packet and message size model

**Decision.** The owner's rule, as ruled for O-021:

- Receive buffers are identical for data and confirmation, so the packet is
  `20 + block` bytes, with `block` one of **1 KiB, 4 KiB, 8 KiB** per instance
  (`block_size`). `max_packet_size` and `min_packet_size` are removed.
- The bitmap of an incomplete message (blocks `0 .. ceil(n / block) - 1`, no
  first/count words) is **one confirmation entry that must fit one datagram**:
  bitmap bytes = `block - 24` (header 20, watermark word 8, incarnation word 8,
  id word 8; amended by [Q-008](Q-008-incarnation.md), it was `block - 16`
  before the incarnation word).
  Therefore `max_message_size = 8 * (block - 24) * block` = 7.8 / 127.2 / 510.5 MiB
  (8 192 000 / 133 431 296 / 535 298 048 bytes); a lower value is configurable,
  and it is the default's upper bound.
- The last block is not padded: the block size is a per-instance constant and
  the receiver derives the block count and the last block's length from the
  message size in the header.
- Multi-window reports are removed; several entries may share a datagram when
  they fit.
- The MTU only has to be at least `20 + block + 28`: 1 KiB fits 1500; 4 KiB and
  8 KiB need 9000. Both peers use the same block size (not negotiated).
- `max_reassembly_bytes` defaults to a value derived from the message size limit
  (four times it).

**Why.** R-16, O-021.

**Applies to.** `config::block_size`, `max_message_size`, `max_reassembly_bytes`;
the block and blocks-entry wire forms ([docs/protocol.md](../../docs/protocol.md));
receiver validation. Wire changes are listed in
[../m0-poc/p1-refactor/wire-changes.md](../m0-poc/p1-refactor/wire-changes.md).

**Consequence kept visible.** The length of a blocks entry is not in the entry:
the reader sizes it from the message it sent, so a blocks entry for a message
the reader does not have pending ends the reading of that datagram (entries
before it are used; one-word entries are placed first by the writer).
