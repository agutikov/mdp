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

## Made in P1a-A4 (size model, Q-007)

| Change | Where |
| --- | --- |
| Packet = `20 + block`, `block` in {1, 4, 8 KiB} per instance; `max_packet_size` / `min_packet_size` removed | `config::block_size` |
| Blocks are not padded: every block but the last carries exactly `block` bytes, the last one the rest of the message (its length follows from `msg_size` and the block size, and is validated) | `wire::parse`, `src/mdp/sender.cc` |
| Parsing needs the instance's block size (a block's payload length is checked against it; single packets and confirmations are at most `block` bytes) | `wire::parse(..., block_size)` |
| Blocks entry (`0x20`): the `first_block \| count` word is gone; the entry is the id word and the bitmap of all blocks of the message from block 0, `ceil(blocks / 64)` words, which fits one datagram (`block - 16` bytes at most); multi-window reports are removed | `wire::parse_bitmap`, `wire::append_blocks_entry`, `receiver_window::poll` |
| The entry's length is known to the reader from the message size, not from the entry; a blocks entry for an unknown message ends the reading of its datagram; writers put one-word entries first; several entries may share a datagram | `parsed::for_each_entry`, `sstate_prepare_confirmations` |
| Largest message `8 * (block - 16) * block` (7.9 / 127.5 / 511 MiB; `block - 24` and 7.8 / 127.2 / 510.5 MiB since P1a-A3b); a size above it is refused before any allocation | `receiver_window::add_block`, `context` validation |

## Made in P1a-A3b (incarnation, Q-008)

| Change | Where |
| --- | --- |
| Confirmation payload: watermark word, **incarnation word** (the sender's run: start time in ms << 14 \| pid, 56 bits, never 0), entries; a heartbeat is the two words (16 bytes) | `wire::encode_confirmation`, `wire::parse` |
| The id field of a confirmation's header (was 0) names the incarnation of the receiver's run that the confirmation answers, 0 when none is known | `sstate_prepare_service_msg`, `parsed::answers` |
| Bitmap bytes of a blocks entry `block - 24`; largest message `8 * (block - 24) * block` | `max_blocks_for`, `msg_confirms_capacity` |
| Watermark and entries count only when the confirmation answers the receiver's current run; a greater incarnation from an address is a new run (state dropped, pending messages end as `peer_restarted`, ids continue); a smaller one is dropped whole | `mdp_peer::observe`, `handle_confirm_msg` |
| Data is sent to a peer only after it answered the sender's incarnation; a queued message that waits as long as a sent one needs to run out of retransmissions ends as `timeout` | `mdp_peer::collect_tx` |
| A confirmation with an incarnation word of 0 or with bits above the 56th is malformed (`flags`); a confirmation shorter than two words is `confirmation_size` | `wire::parse` |

## Made in P1a-A5 (checksum, Q-009)

| Change | Where |
| --- | --- |
| The checksum is **CRC-32C** (Castagnoli, was CRC-32 IEEE) of header bytes 0-15 and the payload, so the same datagram carries another value in bytes 16-19; hardware instruction where present, portable routine otherwise, same result | `wire::crc32c`, `wire::checksum` |
| Default **off** (was on): bytes 16-19 are 0 unless `checksum=crc32c`; value `crc32` of the key is removed | `config::checksum`, `checksum_mode` |
| A receiver with the checksum on drops a datagram whose field is 0 (a sender with it off) as `malformed_checksum`; both ends use one setting | `wire::parse` |

## Made in P2-S5c (stop sequence, W-17, R-25)

Owner-sanctioned protocol addition (O-038): one new service packet type and its entry type; design and worked
packet sequences in `../open_questions/stop-sequence-design.md`.

| Change | Where |
| --- | --- |
| Service type `0x02` (flags `0x82`): the **closing notice**. Header `id` = the incarnation of the receiver's run it addresses (0: none), `size` = payload bytes. Payload: the sender's incarnation word (56 bits, never 0), then 0..n entry words naming ids the sender refused. A multiple of 8 bytes, at least 8, at most one block; another shape is malformed (`confirmation_size`, `flags`, `id`). Packet class `closing`; a service datagram of another type stays `other` | `wire::service_closing`, `wire::parse` |
| Entry type `0x04` (`entry_refused`): a message id the closing side refused (new while closing: not stored, not confirmed). Valid only in a closing notice; a confirmation that carries it is malformed | `wire::entry_refused`, `wire::parse_entry_word` |
| A closing side takes no new peers and no new message ids; a peer that gets a notice ends the named pending messages and its queued ones as refused (known not delivered) | `receiver.cc`, `peer.cc`, `sender_window.cc` |

Unchanged: the 20-byte header, flags of data and confirmations, entry types `0x40`, `0x20`, `0x08` (the delivered entry
leaves in P5), incarnation words, ids.

