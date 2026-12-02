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

## Packet kinds

- **Data**: flags 0, payload is the message when it fits one datagram (1 to
  `max_packet_size - 20` bytes; an empty message is not part of the protocol).
- **Block**: flags `0x20` (multipart), a message of `n` bytes that does not fit
  one datagram. With `p = max_packet_size - 20` the message is `ceil(n / p)`
  blocks; block `b` is a datagram with the message id, size field `n`, block
  sequence number `b` and exactly `p` payload bytes: message bytes
  `[b*p, min((b+1)*p, n))`, the last block padded with zeros. A receiver finds
  `p` as the length of any block's payload, the block count as `ceil(n / p)`
  and where the block goes as `b*p`; blocks of one message must agree on `n` and
  on the payload length. An example: 5000 bytes at `max_packet_size` 1472 are
  4 datagrams of 1472 bytes; the last carries 644 message bytes.
- **Service**: flag `0x80`; the low four bits are the type. Type 1 is the
  confirmation; a service packet of another type is counted as `other` and
  ignored.
- **Confirmation**: payload is a watermark word followed by entries (a
  packet with only the watermark is a heartbeat). The watermark word is the
  sender's complete-confirmed id: every message to the receiver of the packet
  up to that id is settled. An entry starts with a word that has its type in the
  top byte and the message id in the low 56 bits: `0x40` the message (all of it,
  all its blocks) was received, `0x08` the application took the message,
  `0x20` some blocks of a larger message are present. The blocks entry has two
  more words: first block (32 bits) and count (32 bits), then the bitmap of the
  `count` blocks starting at the first (bit `i` of byte `j` is block
  `first + 8j + i`; zero padded to a multiple of 8 bytes; bits from `count` on
  are zero). A message with many blocks is reported in several windows. The
  sender ORs what it learns; a message is complete when all its blocks are
  confirmed or a `0x40` entry arrives.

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
A block datagram is also malformed (`block`) when its payload is empty, the
message it announces fits one datagram, or its block number is not below
`ceil(size / payload)`; a blocks entry when its count is 0, its bitmap does not
fit the datagram or it has bits set from `count` on. A dropped datagram is not
confirmed.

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
present for every incomplete message, and reports its progress at most once per
`peer_heartbeat_delay` per message. Before any buffer is allocated the announced
size is compared with `max_message_size`, the datagram size with
`min_packet_size`, and the number and total memory of the incomplete messages
(all peers together) with `max_incomplete_messages` and `max_reassembly_bytes`;
blocks over a limit are dropped **unconfirmed** (the sender retransmits and is
admitted when room appears) and counted. A block whose message size or payload
length disagrees with the earlier blocks of its message is dropped and counted.
An incomplete message that got no new block for `reassembly_timeout` is
released; the sender's retransmission starts it again, but blocks the sender
already counts as confirmed are not sent again, so the message then ends as
`timeout` at the sender (not delivered). Keep the timeout above 64 times
`packet_retransmission_timeout` (the library warns at start otherwise). When
the delivery queue is full at the last block, that block is not recorded and not
confirmed.

Both ends should use the same `max_packet_size`: a datagram larger than the
receiver's is truncated by the kernel and dropped as malformed.
