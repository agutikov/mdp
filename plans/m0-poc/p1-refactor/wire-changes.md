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

Unchanged: header size and field order, flag bits, confirmation layout (watermark word then entries), ids.
No version or magic field was added (Q-001: no protocol redesign).
