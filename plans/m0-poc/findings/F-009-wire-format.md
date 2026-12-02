# F-009 — Wire format

**Where.** `mdp_msg_header` is packed, 20 bytes, host byte order; `crc32` is set
to a constant (`0xCCCCCCCC`) and never checked; no version or magic; message id
space is 54 bits (`MDP_MSG_ID_MAX`) with no wrap handling; `set_flags` ORs and
cannot clear bits.

**Consequence.** Not portable across endianness, no corruption detection
(integrity tests in P2 must carry their own check), no protocol versioning.
Wire changes are limited by Q-001.

**Status: confirmed.** Output of `tools/witnesses/F-009/run.sh` (also `expected.txt`):

```
captured datagrams: yes
header length (datagram length - payload size field): 20
id field stored little-endian (first 8 bytes == pack('<Q', id)): yes
crc32 field values on the wire: 0xcccccccc
magic or version byte: none (flags occupy the top byte of the id word; bits seen: 0x00)
datagram with crc32 = 0x12345678 (not a checksum of anything): accepted and confirmed: yes
source lines using the id-space limit: 1 (the definition only)
set_flags: 39: inline void set_flags(uint8_t flags) { flags_and_id |= ((uint64_t)flags) << 56; }
```

The header is 20 little-endian bytes (host order); `crc32` is the constant
`0xcccccccc` on the wire and any value is accepted; there is no version or
magic; the 54-bit id limit is defined and never used (no wrap handling).
Kind: design limit.

**Disposition (P1-S6):** header and confirmation words are in network byte order and `crc32` is a real checksum, checked (`checksum = crc32|off`); ids above 2^53 are not produced or accepted (the sender stops loudly before that). No version or magic field: not changed (no protocol redesign). See `../p1-refactor/wire-changes.md`.

**Disposition (P1a-A5):** the checksum is CRC-32C (hardware instruction where present), default **off**, covering the header without the field plus the payload; analysis and measured cost in `../open_questions/checksum.md`, decision [Q-009](../../../decisions/Q-009-checksum.md) (default pending owner review, O-022). The witness `tools/witnesses/F-009` describes the original and is unchanged.
