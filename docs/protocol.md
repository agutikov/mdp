# Wire protocol

Describes the datagrams the library sends and accepts today. One UDP datagram
is one protocol packet. All multi-byte fields are in network byte order.

## Header (20 bytes)

| Bytes | Field |
| --- | --- |
| 0-7 | flags (top byte) and message id (low 56 bits) |
| 8-11 | size: payload bytes that follow the header |
| 12-15 | block sequence number (0: messages are single-packet) |
| 16-19 | CRC-32 of bytes 0-15 followed by the payload; 0 when `checksum=off` |

The checksum is CRC-32 as in zlib (IEEE 802.3, reflected, initial and final
xor `0xFFFFFFFF`). Message ids to one peer are 1, 2, 3, ...; ids above 2^53 are
not produced and not accepted.

## Packet kinds

- **Data**: flags 0, payload is the message (1 to 1024 bytes sent; an empty
  message is not part of the protocol).
- **Service**: flag `0x80`; the low four bits are the type. Type 1 is the
  confirmation; a service packet of another type is counted as `other` and
  ignored.
- **Confirmation**: payload is a watermark word followed by entry words (a
  packet with only the watermark is a heartbeat). The watermark word is the
  sender's complete-confirmed id: every message to the receiver of the packet
  up to that id is settled. An entry word has its type in the top byte
  (`0x40` the datagram of that message was received, `0x08` the application
  took the message) and the message id in the low 56 bits.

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
A dropped datagram is not confirmed.
