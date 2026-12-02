# F-005 — Sizes from the wire are not checked against the datagram length

**Where.** `handle_data_msg` copies `msg_size_bytes` bytes from a 1984-byte
buffer (`peer_copy_rcvd_data`); `handle_confirm_msg` derives the entry count from
`msg_size_bytes` and reads that many `uint64_t`s; `msg_len` is not consulted;
header length is not checked (short datagram, flags from stale buffer).

**Suspicion.** A crafted or corrupt datagram makes the receiver read past the
packet (and past the buffer). Also a datagram shorter than the header reads
leftover bytes of the previous packet.

**Witness.** `tools/witnesses/F-005/run.sh`: crafted datagrams to an
AddressSanitizer build of the original (`tools/witnesses/build_original_asan.sh`,
second Meson build dir under `build/original/`, git-ignored) and one short
datagram to the ordinary original build.

**Status: confirmed (wrong answer, remotely triggerable out-of-bounds read).**
Output of `tools/witnesses/F-005/run.sh` (also `expected.txt`):

```
(a) AddressSanitizer: global-buffer-overflow READ in peer_copy_rcvd_data
(a) peer aborted: yes
(b) AddressSanitizer: global-buffer-overflow READ in peer_consume_confirmations
(b) peer aborted: yes
(c) well-formed datagram, id 0x102030405: confirmed: yes
(c) 1-byte datagram: confirmed as id 0x1020304ff built from the previous header: yes
```

(a) a data datagram of 120 bytes claiming 16 MiB: the receiver copies 16 MiB
out of its global receive state (`mdp.cc:372`). (b) a confirmation datagram
claiming 0xFFFFFFF0 bytes: the entry loop reads past the buffer (`mdp.cc:400`).
(c) a 1-byte datagram is accepted as a data message whose header is the
previous datagram's header with one byte replaced. The unchecked length is
also the source of the heap allocation of `msg_size_bytes` bytes in (a).
Kind: bug.

**Disposition: fixed in P1-S6.** Every datagram is validated (`wire::parse`); malformed ones are counted by reason and dropped. Moved to [regressions.md](regressions.md) with `tests/test_malformed.cc`.

P1-S7 extended the rule to the sizes announced by block datagrams: the size of a
message is compared with `max_message_size` and the reassembly limits before any
allocation (`tests/test_reassembly.cc`).
