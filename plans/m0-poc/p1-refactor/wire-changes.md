# Wire changes made in P1 (for the S9 report)

Allowed by Q-001 and the phase README; each is listed with the commit that made it.

| Change | Finding | Where |
| --- | --- | --- |
| Header and confirmation words in network byte order (were host order, little-endian in practice) | F-009 | `src/mdp/wire.cc` |
| `crc32` field is a CRC-32 of header bytes 0-15 and the payload, checked on receipt; was the constant `0xCCCCCCCC`, unchecked. Config `checksum = crc32\|off` (off writes 0 and checks nothing) | F-009 | `src/mdp/wire.cc`, `config::checksum` |
| Every datagram is validated against its length, flags, ids; malformed ones are dropped and counted by reason | F-005 | `wire::parse` |
| Zero-size data message is not part of the protocol (dropped, unconfirmed) | F-011 | `wire::parse` |
| Id 0 and ids above 2^53 are not accepted | F-009 | `wire::parse` |
| Entry word type `0x08` (delivered to the application) added next to `0x40` (received) | O-003 | `wire::entry_delivered` |
| Messages larger than one datagram: flag `MULTIPART` (0x20) with the block sequence number; `msg_size` is the size of the whole message, every block carries exactly `max_packet_size - 20` payload bytes (last one zero padded); no new field | F-004 | `src/mdp/wire.cc`, `src/mdp/blocks.h` |
| Entry type `0x20` (blocks): word with id, word `first_block(32) \| count(32)`, bitmap words; reports the blocks present of an incomplete message, in windows. A complete message is confirmed by the plain `0x40` entry | F-004 | `wire::parse_entry`, `wire::append_blocks_entry` |

Unchanged: header size and field order, flag bits, confirmation layout (watermark word then entries), ids.
No version or magic field was added (Q-001: no protocol redesign).
