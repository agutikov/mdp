# Wire protocol

Describes the datagrams the library sends and accepts today. One UDP datagram
is one protocol packet. All multi-byte fields are in network byte order.

## Header (20 bytes)

| Bytes | Field |
| --- | --- |
| 0-7 | flags (top byte) and message id (low 56 bits) |
| 8-11 | size: payload bytes that follow the header; for a block of a larger message, the size of the whole message |
| 12-15 | block sequence number (0 in a single-packet message) |
| 16-19 | CRC-32 of bytes 0-15 followed by the payload; 0 when `checksum=off` |

The checksum is CRC-32 as in zlib (IEEE 802.3, reflected, initial and final
xor `0xFFFFFFFF`). Message ids to one peer are 1, 2, 3, ...; ids above 2^53 are
not produced and not accepted.

## Size model

Every datagram is at most `20 + block` bytes, where the block size is a
per-instance setting, `block_size`: 1 KiB, 4 KiB or 8 KiB. A receiver posts
identical buffers for data and confirmations before it knows which a datagram
is, so a confirmation fits the same `20 + block` bytes as a data packet. The
bitmap of an incomplete message is one confirmation entry (below), which must fit
one datagram; that bounds the message size:

| Block | Datagram | Bitmap of the largest message | Blocks | Largest message |
| --- | --- | --- | --- | --- |
| 1 KiB | 1044 | 1008 bytes | 8 064 | 8 257 536 bytes (7.9 MiB) |
| 4 KiB | 4116 | 4080 bytes | 32 640 | 133 693 440 bytes (127.5 MiB) |
| 8 KiB | 8212 | 8176 bytes | 65 408 | 535 822 336 bytes (511 MiB) |

The bitmap has `block - 16` bytes: the datagram is the 20-byte header, the
8-byte watermark word, the 8-byte id word of the entry and the bitmap. The
largest message is `8 * (block - 16) * block` bytes; `max_message_size` may be
set lower and defaults to it. The network MTU has to be at least
`20 + block + 28` (IPv4 and UDP headers): 1 KiB blocks fit an MTU of 1500, 4 KiB
and 8 KiB blocks need 9000. Both peers must use the same block size; the
protocol does not negotiate it, and a datagram longer than the receiver's
`20 + block` arrives truncated and is dropped as malformed.

## Packet kinds

- **Data**: flags 0, payload is the message when it fits one block (1 to
  `block_size` bytes; an empty message is not part of the protocol).
- **Block**: flags `0x20` (multipart), a message of `n` bytes that does not fit
  one block. With `p = block_size` the message is `ceil(n / p)` blocks; block
  `b` is a datagram with the message id, size field `n`, block sequence number
  `b` and the payload: message bytes `[b*p, min((b+1)*p, n))`. Every block but
  the last has exactly `p` bytes; the last one has the rest and is not padded.
  The receiver derives the block count `ceil(n / p)`, where a block goes
  (`b*p`) and the length of the last block (`n - (count - 1) * p`) from the
  header and its own block size. An example: 5000 bytes at 1 KiB blocks are 5
  datagrams, four of 1044 bytes and one of 20 + 904.
- **Service**: flag `0x80`; the low four bits are the type. Type 1 is the
  confirmation; a service packet of another type is counted as `other` and
  ignored.
- **Confirmation**: payload is a watermark word followed by entries (a
  packet with only the watermark is a heartbeat). The watermark word is the
  sender's complete-confirmed id: every message to the receiver of the packet
  up to that id is settled. An entry starts with a word that has its type in the
  top byte and the message id in the low 56 bits: `0x40` the message (all of it,
  all its blocks) was received, `0x08` the application took the message,
  `0x20` some blocks of a larger message are present. The blocks entry is the id
  word followed by the bitmap of all blocks of the message, from block 0 (bit `i`
  of byte `j` is block `8j + i`; `ceil(blocks / 64)` words, so the length is a
  multiple of 8 bytes; bits from the block count on are zero). The entry has no
  length or window field: the reader knows the block count from the message it
  sent. A datagram may carry several entries; a sender of confirmations puts the
  one-word entries first. The reader of a blocks entry for a message it does not
  have pending cannot size it and stops there: the entries after it in that
  datagram are not read (counted as one ignored confirmation entry; everything
  still wanted is reported again). The sender ORs what it learns; a message is
  complete when all its blocks are confirmed or a `0x40` entry arrives.

## Reliability and the packet filter

A data packet is retransmitted with exponential back-off until a received confirmation arrives; a received message is confirmed until the watermark passes it; a delivered confirmation is sent once the application took the message and repeated `delivered_repeats` times. `config::filter` (see `mdp/filter.h`) can drop, duplicate and delay datagrams in tests.

## Validation

A datagram is dropped, counted under exactly one reason and never read beyond
the bytes received when: it is shorter than the header (`short_header`); its
declared size exceeds the bytes received or the kernel truncated it
(`size_exceeds_datagram`); its checksum does not match, with `checksum=crc32`
(`checksum`); its flags are not one of the legal forms above, or a reserved
field is set (`flags`); a data message has id 0 or above 2^53, or an entry or
the watermark does (`id`); a data message is empty (`empty_message`); a
confirmation payload is not a whole number of words (`confirmation_size`).
A single-packet data message longer than `block_size` and a confirmation longer
than `block_size` are dropped as `size_exceeds_datagram` and `confirmation_size`.
A block datagram is also malformed (`block`) when the message it announces fits
one block, its block number is not below `ceil(size / block_size)`, or its payload
is not `block_size` bytes (the last block: the rest of the message). A blocks
entry is malformed (`block`, found when the entries are read) when its bitmap does
not fit the datagram or has bits set from the block count on. A dropped datagram is
not confirmed.

## Large messages

Selective retransmission: every block has its own timer (the same back-off as a
single packet, starting when the block is sent); a block present in the receiver's
bitmap is never sent again, one that is not is sent again when its timer
expires. After `retransmission_retry_limit` retransmissions of one block the
message is given up (`timeout`, outcome unknown). The message stays pending, and
holds the watermark back, until every block is confirmed.

The sender prepares service datagrams (confirmations, heartbeats) of all peers
before data in every round of the sender thread, and sends at most 32 data
datagrams per peer per round (retransmissions first, then blocks and messages in
order of their ids), so a large message cannot starve confirmations.

The receiver keeps a buffer of the announced size and the bitmap of the blocks
present for every incomplete message, and reports its progress (the whole
bitmap, one entry) at most once per `peer_heartbeat_delay` per message. Before
any buffer is allocated the announced size is compared with `max_message_size`
(and so with the largest the block size carries), and the number and total memory
of the incomplete messages (all peers together) with `max_incomplete_messages`
and `max_reassembly_bytes`; blocks over a limit are dropped **unconfirmed** (the
sender retransmits and is admitted when room appears) and counted. A block whose
message size disagrees with the earlier blocks of its message is dropped and
counted. `max_reassembly_bytes` defaults to four times the largest message size
in effect.
An incomplete message that got no new block for `reassembly_timeout` is
released; the sender's retransmission starts it again, but blocks the sender
already counts as confirmed are not sent again, so the message then ends as
`timeout` at the sender (not delivered). Keep the timeout above 64 times
`packet_retransmission_timeout` (the library warns at start otherwise). When
the delivery queue is full at the last block, that block is not recorded and not
confirmed.

Both ends must use the same `block_size`: a datagram larger than the receiver's
is truncated by the kernel and dropped as malformed, and blocks of another size
are dropped as malformed.
