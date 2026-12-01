# F-005 — Sizes from the wire are not checked against the datagram length

**Where.** `handle_data_msg` copies `msg_size_bytes` bytes from a 1984-byte
buffer (`peer_copy_rcvd_data`); `handle_confirm_msg` derives the entry count from
`msg_size_bytes` and reads that many `uint64_t`s; `msg_len` is not consulted;
header length is not checked (short datagram, flags from stale buffer).

**Suspicion.** A crafted or corrupt datagram makes the receiver read past the
packet (and past the buffer). Also a datagram shorter than the header reads
leftover bytes of the previous packet.

**Witness to build.** Send a datagram with `msg_size_bytes = 0xFFFFFFFF` under
AddressSanitizer.
