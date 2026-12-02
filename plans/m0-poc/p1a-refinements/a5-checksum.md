# P1a-A5 — What does the checksum protect? (O-022)

**Goal.** Decide with evidence whether the header carries a checksum, which, and
what it covers — given the owner's layout rule: **no tail fields, no checksum at
the end** (header iovec + pure payload iovec).

## Analysis to write (`../open_questions/checksum.md`, with measurements)

- **UDP's checksum** is a 16-bit ones'-complement sum: it misses swapped 16-bit
  words, compensating errors, and zeroed segments; in IPv4 a zero field means
  "no checksum"; on loopback the kernel does not compute it at all
  (`CHECKSUM_PARTIAL`/skipped), and with NIC offload the host may never verify
  data that was damaged between the NIC verification and the application
  (DMA, bus, memory, buggy driver). It also protects each datagram **separately**.
- **What an MDP-level check adds**: (1) detection of damage not covered above;
  (2) the **header** is what drives the state machine (ids, flags, sizes): a
  bit flip there causes a wrong action, not just a bad payload — a header-only
  checksum is cheap and probably the part that matters; (3) the **reassembled
  message**: each block has its own UDP checksum, so fragmenting at MDP level gains
  nothing for per-block integrity, but an end-to-end check over the whole message
  catches reassembly bugs (wrong block placed, stale block of a previous message
  with a reused id) — a per-message check, carried in the first block or the
  completion confirmation, not per block.
- **Costs**: a standalone microbenchmark (not the full stack; the throughput
  comparison with the original is A2, which runs last): software CRC-32
  (current), CRC-32C with the SSE4.2 instruction, a fast non-CRC hash (xxHash)
  over 64 B header and 1/4/8 KiB payloads; GB/s and cycles per packet per core
  at the release build type.
- **Layout**: a checksum field **in the header** covering header-without-field
  plus payload does not need a tail (the sender computes over the two iovecs;
  one pass). That is compatible with R-17.

## Work after the owner's ruling

Apply: algorithm, coverage (header only / header+payload / per-message), default
(on/off) and key names; update `wire.cc`, docs (generated `--check`), the
malformed-reason counters, tests (corruption demonstration of S8 adapted), and
`wire-changes.md`.

## Exit criteria

Note + numbers committed; the ruling recorded as a decision; implementation
matches; F-009 disposition updated.

## Result

Done. Analysis and measurements: [../open_questions/checksum.md](../open_questions/checksum.md);
microbenchmark `tools/bench_checksum/` (output `result.txt`, governor `powersave`
stated beside the numbers). Default applied and recorded as
[Q-009](../../../decisions/Q-009-checksum.md), **pending owner review**: CRC-32C
(instruction where present, portable fallback with the same result), header
field, off by default, coverage header-without-field plus payload; `checksum=crc32`
is replaced by `crc32c`. Wire change in `../p1-refactor/wire-changes.md`; F-009
disposition updated; test vectors (CRC-32C check value, RFC 3720 patterns,
hardware = software for every length and alignment), fixtures recomputed, peer
corruption demonstration adapted (off by default shows delivered damage; `crc32c`
drops and retransmits). Open for the owner: see section 4 of the note.
