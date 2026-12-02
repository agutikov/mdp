# Messages larger than one block: design note (P1-S7, size model revised in P1a-A4)

First commit of the stage; it fixes the rules before code and extends
[reliability-design.md](reliability-design.md) (nothing there is contradicted:
the message-level windows, watermark, dedup set and delivery queue stay as
they are). **Sections 1, 2, 3 (entry layout), 5 (limits) and the block
arithmetic follow the owner's size model
([Q-007](../../decisions/Q-007-size-model.md)): the stage's first design (padded
last block, `max_packet_size`, block windows) was replaced.** Cited by nothing
in the product.

## 1. Blocks

`H` = 20 (header). The block size `p` = `block_size` ∈ {1 KiB, 4 KiB, 8 KiB} is
the payload of a full datagram; a datagram is at most `H + p`. Receive buffers are
the same for data and confirmations (the receiver does not know which a datagram
is before reading it), so a confirmation also fits `H + p`.

Message of `n` bytes (1 <= n <= `max_message_size` <= 8 * (p - 24) * p):

* `n <= p`: one datagram, flags 0, `size` = n, `block` = 0. **The S6 packet,
  unchanged.**
* `n > p`: `count = ceil(n / p)` blocks (>= 2). Block `b` is a datagram with
  flags `MULTIPART` (0x20), the message id, `size` = **n** (the whole message),
  `block` = b and the payload: bytes `[b*p, min((b+1)*p, n))` of the message.
  Every block but the last has exactly `p` bytes; the last has `n - (count-1)*p`
  bytes and is **not padded**.

Why no padding is needed now: the receiver knows `p` (its own setting, equal on
both ends), so with `size` = n and `block` = b it derives the count, the offset
`b*p` and the real length `min(p, n - b*p)` without learning anything from the
datagram length; a block whose payload length is not that length is malformed.
The earlier design learnt `p` from the datagram and had to pad. Mismatching
settings are not negotiated: a longer datagram is truncated (malformed), a block
of another size fails the length check.

Boundary arithmetic (`p` = 1024; 0 is not a message):

| n | 0 | 1 | p-1 | p | p+1 | 2p | 2p+1 | k*p | max (n = 8 192 000) |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| datagrams | none | 1 | 1 | 1 | 2 | 2 | 3 | k | 8 000 |
| flag | - | no | no | no | yes | yes | yes | yes (k>=2) | yes |

## 2. Computed sizes

The whole bitmap of an incomplete message is one confirmation entry (section 3).
Datagram = header 20 + watermark word 8 + incarnation word 8 + id word 8 + bitmap, so at most
`p - 24` bitmap bytes = `8 * (p - 24)` blocks = `8 * (p - 24) * p` message bytes (P1a-A4 had `p - 16`
before the incarnation word of Q-008 took 8 bytes):

| block `p` | datagram | bitmap bytes | max blocks | max message |
| --- | --- | --- | --- | --- |
| 1 KiB | 1044 | 1000 | 8 000 | 8 192 000 (7.8 MiB) |
| 4 KiB | 4116 | 4072 | 32 576 | 133 431 296 (127.2 MiB) |
| 8 KiB | 8212 | 8168 | 65 344 | 535 298 048 (510.5 MiB) |

MTU: at least `20 + p + 28`; 1 KiB fits 1500, the others need 9000.

Worked row, 4 MiB (4,194,304 bytes) at 1 KiB blocks: 4096 blocks, the last
carries 1024 bytes (the size is a multiple of the block); bitmap = 64 words =
512 bytes, entry = 1 + 64 = 65 words = 520 bytes, one datagram of
20 + 16 + 520 = 556 bytes against 4.2 MB of data. At 5000 bytes: 5 blocks, the last
has 904 bytes, bitmap 1 word, entry 2 words, datagram 20 + 16 + 16 = 52 bytes.
The largest message at 1 KiB: 8000 blocks, 125 words, entry 126 words = 1008
bytes, datagram exactly 20 + 16 + 1008 = 1044.

## 3. Confirmations of multi-block messages

Existing entries (one word: type byte + 56-bit id) keep their meaning. A
multi-block message is **complete** exactly when the plain *received* entry
`0x40 | id` is sent for it, as for a single packet; the sender settles it the
same way (`received_by_peer`). So the "complete flag" of the owner's note is the
entry type itself, and everything after completion (dedup, pending
confirmation until the watermark, delivered entry) is the S6 path.

New entry type `0x20` = *blocks* (progress of an incomplete message). Layout
(all words big-endian, the type byte at the top of word 0, as the other types):

```
word 0   0x20 | message id (56 bits)
words 1.. bitmap of ALL blocks of the message: bit i of byte j = block 8j + i
          (LSB first), ceil(count / 64) words, bits >= count are 0
```

An entry says exactly which blocks are present. Neither the block count nor a
window is in the entry: the reader knows the message (the sender holds it) and
sizes the bitmap from it. A reader that does not have the message pending (it was
settled, or never sent) cannot size the entry and stops reading that datagram;
the writer puts one-word entries first so that they are not lost, and the report
is repeated while it matters. Several entries may share a datagram when they fit
(an entry is never split); a report waits for a datagram with room.

A report of an incomplete message is the whole bitmap, one entry. The sender
merges by OR (monotone: a late old report cannot un-confirm a block).

Worked example (p = 1024, n = 3500: blocks 0..3, the last has 428 bytes and no
padding; id 7; rto 200 ms; block 2 is lost):

| t (ms) | event | S state | R state / sends |
| --- | --- | --- | --- |
| 0 | S begins id 7, sends blocks 0,1,2,3 (deadline 200 each) | pending {7}, confirmed bits 0000 | |
| 1 | R gets 0,1,3 (2 lost); new message: limits ok, buffer 3500 B + 8 B bitmap reserved | | bits 1011 = 0x0B, have 3 of 4; report due now |
| 1 | R sends `0x20\|7` and the bitmap word `0B 00 .. 00` (one entry, 2 words) | | |
| 2 | S: bits 0,1,3 confirmed, their deadlines erased | confirmed 1011 | |
| 200 | S: block 2 due: retransmission 1 (only block 2), deadline 600 | attempts[2]=1 | |
| 201 | R gets block 2: have 4 of 4: complete; message delivered to the queue; reassembly state freed; `accept(7)` | | sends plain `0x40\|7` |
| 202 | S: received entry: settle: `received_by_peer`, all block deadlines erased | pending {} | |

Variants. *Report lost:* at 200 S retransmits blocks 0,1,3 too (all unconfirmed
past their deadline); R counts three duplicate blocks (`blocks_duplicate`), marks
the message dirty and re-sends the report within `peer_heartbeat_delay`. *Last
block lost, everything else confirmed:* only block 3 is retransmitted.
*Completion entry lost:* S retransmits the last unconfirmed block(s); R finds
id 7 in the confirmed set: duplicate message, plain entry re-armed (S6 rule).
*Delivery queue full at completion:* the completing block is **not recorded**
(its bit stays 0, nothing confirmed for it, `rx_queue_full`); the other
blocks stay in the reassembly buffer; the sender retransmits that block after
its timeout and the completion is tried again.

## 4. Sender: selective per-block retransmission, per-round budget

State per multi-block message in `sender_window::pending`: `count`,
`next_new` (blocks never sent), confirmed bitmap, per block `attempts` and
`deadline`. A single global ordered set holds `(deadline, id, block)` of
blocks sent and not confirmed; a block's deadline starts when it is *emitted*
(taken by the sender thread), never when it was merely due.

`sender_window::take(now, max)` returns at most `max` block transmissions:
first blocks whose deadline passed (retransmission k waits
`rto * 2^min(k,6)`, as a single packet; a due block whose attempts reached
`max_retries` abandons its message: event `timeout`, outcome unknown, all its
state erased), then never-sent blocks in FIFO order of message id (a message
is started only when the earlier messages have emitted all their blocks).
Only blocks absent from the merged bitmap are ever resent, each after its own
deadline: a lost block costs one retransmission, not a message.

Watermark: message-level and unchanged. A message is pending until every block
is confirmed (bitmap full, or the plain received entry); the watermark is
(smallest pending id) - 1 as before, so a half-sent large message holds it
back like any unconfirmed message.

**Per-round budget** (one round = one `sendmmsg` batch of at most 1024
datagrams): (1) for every peer the service datagrams are prepared first:
up to 32 datagrams of confirmation entries (each carries the watermark; this
includes block reports) or one heartbeat; (2) then data, at most 32 datagrams
per peer: due retransmissions first, then new blocks/messages FIFO. A 4 MiB
message at 1 KiB blocks is 4096 blocks = 128 rounds of 32; in every one of those rounds
the confirmations owed to the peer are prepared before any block, so a
confirmation waits at most the duration of one round. Data cannot take the slots
of control packets because slots are assigned to control first and data takes
`min(free, 32)`.

## 5. Receiver: reassembly, limits, validation before allocation

Per peer (inside `receiver_window`, a pure state machine, time passed in):
`id -> {n, count, buffer(n), bitmap, have, last_progress, report state}`.
A block datagram (id, n, b, payload; p = the block size) is handled in this order; nothing
is allocated before step 5:

1. parse (`wire::parse`, with the block size): flags exactly `MULTIPART`;
   `n > p`; `b < ceil(n/p)`; payload length `p` (the last block: `n - (count-1)*p`);
   checksum; else *malformed*, new reason `block` (counted with the other reasons, dropped, never confirmed);
2. `id <= pccmid`: stale, dropped, counted (as S6);
3. id in the confirmed set (complete earlier): duplicate message, plain entry
   re-armed (as S6);
4. known incomplete message: `n` must equal the stored one, else
   dropped and counted `blocks_mismatch` (nothing changes); a block already
   present is dropped and counted `blocks_duplicate` and the report is re-armed;
   otherwise copied into place, bit set, `last_progress = now`; last block ->
   completion (below);
5. unknown message, validated **before any allocation**:
   `n <= max_message_size`, which is at most `8 * (p - 24) * p` so the block
   count is within the bitmap one datagram holds, else `blocks_oversized`; fewer than
   `max_incomplete_messages` incomplete messages (all peers); and `n +
   bitmap bytes` fits `max_reassembly_bytes` (all peers). Over a limit: the
   block is dropped **unconfirmed** and counted `blocks_dropped_limit`; the
   sender retransmits and is admitted once something completed or expired.
   Only then `buffer(n)` and the bitmap are allocated, once.

This is the F-005 class closed for sizes: the only size read from the wire
that sizes an allocation is `n`, and it is compared with the configured limit
first; the block size is the instance's own.

Completion: the buffer is handed to the delivery queue (one copy happened
already: datagram -> reassembly buffer; none at delivery), the state is
freed, memory released, and `accept(id)` makes the plain received entry due now.
Reassembly memory (`n + bitmap`, gauge `reassembly_bytes`) never exceeds
`max_reassembly_bytes` because every reservation goes through one counter
(under a mutex) shared by all peers of the instance, which is checked
before allocating.

Limits (defaults): `max_message_size` 0 = the most the block size carries
(8 * (p - 24) * p: 7.8 / 127.2 / 510.5 MiB; a lower value is configurable, a higher
one refused); `max_reassembly_bytes` 0 = four times the message size limit in
effect (an explicit value must be >= `max_message_size`: a configuration that
could never accept a legal message is refused); `max_incomplete_messages` 1024;
`reassembly_timeout` 30 s; `block_size` 1 KiB. There is no minimum packet size:
the block size is fixed per instance, so the bitmap a peer can make us allocate is
at most `p - 24` bytes per message.

Garbage collection: a message with no new block for `reassembly_timeout` is
released (counted `reassemblies_expired`); the timer restarts at every new
block, not only at the first (a slow legal transfer must not be killed; an
attacker is held by the limits, not by the timer). When the watermark of the peer
passes an incomplete id (the sender abandoned it) the state is released at
once. The sender's retransmission re-creates it if it is still alive.
**Known limit:** blocks the sender already holds as confirmed are not sent again,
so a message whose state is released while the sender still sends is not
completed and ends as `timeout` (outcome unknown, here: not delivered). The
timeout must therefore exceed the longest retransmission wait (64 *
`packet_retransmission_timeout`); the context warns at start when it does not.

Flood: `max_incomplete_messages` = 4, 100 distinct ids each announcing 1 MiB:
blocks 0 of ids 1..4 are accepted (4 messages, 4 MiB + bitmaps), the other
96 are dropped unconfirmed (`blocks_dropped_limit` = 96, gauges stay at 4 and
4 MiB + 4 bitmaps); after `reassembly_timeout` the gauges read 0 and a new
message is accepted. The same with `max_reassembly_bytes` = 3 MiB + 1 and
`max_incomplete_messages` large: three accepted, the fourth refused by bytes.

Idle-peer eviction additionally requires no incomplete message.

## 6. Stats (schema 5)

Counters (instance and per peer): `blocks_sent` (block datagrams handed to the
kernel, retransmissions included), `blocks_retransmitted`, `blocks_received`
(well-formed block datagrams), `blocks_duplicate`, `blocks_mismatch`,
`blocks_oversized`, `blocks_dropped_limit`, `reassemblies_expired`,
`malformed_block`. Gauges: `incomplete_messages` (now produced),
`reassembly_bytes`. `tx_data_*`/`rx_data_*`/`messages_sent`/`messages_received`
count data datagrams, blocks included (their descriptions say so).

## 7. Not done here

No flow or congestion control (a message is sent as fast as the budget allows;
a lost block is repaired by its timer); the sender holds queued messages until
confirmed, so sender memory is (messages) * (size): bounded by
`max_enqueued_messages` only, the application sizes it.
