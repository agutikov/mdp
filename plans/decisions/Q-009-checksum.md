# Q-009 — Datagram checksum: CRC-32C in the header, off by default

**Status: default pending owner review.** Taken from the owner's standing
default for O-022 (the owner has not revised it); a ruling replaces it.

**Decision.** As the O-022 default, in its words: a checksum **field in the
header** (no tail, R-17), default **off** on loopback/benchmarks, algorithm
**CRC-32C with hardware support**, covering the header without the checksum
field plus the payload, computed over the two iovecs. As built:

- `config::checksum` is `off` (default) or `crc32c` (`checksum_mode`); the old
  value `crc32` is gone (no backward compatibility).
- Header bytes 16-19 hold the CRC-32C of bytes 0-15 followed by the payload, 0
  when off. It is one pass, no field after the payload.
- `wire::crc32c` uses the processor's instruction (SSE4.2 on x86-64, chosen at
  run time; the CRC extension on Arm when compiled for it) and otherwise a
  portable slice-by-8 routine, `wire::crc32c_software`, with the same result
  (test: every length 0..280 at nine alignments, and a split input).
- A mismatch is dropped and counted `malformed_checksum`. A receiver with
  the checksum on drops datagrams of a sender with it off; both ends use the
  same setting.
- Not built: a header-only mode, an end-to-end per-message check, a rule that
  switches the checksum on for non-loopback addresses.

**Numbers** (`tools/bench_checksum/run.sh`, committed output
`tools/bench_checksum/result.txt`; Intel i9-14900HX pinned to one P-core thread,
**governor `powersave`**, 3.8 GHz, host loaded: orientation, not benchmark-grade;
16 header bytes plus payload):

| Algorithm | 1 KiB GB/s | 4 KiB GB/s | 8 KiB GB/s | 8 KiB ns/packet |
| --- | --- | --- | --- | --- |
| CRC-32 IEEE bytewise (previous) | 0.48 | 0.47 | 0.47 | 17400 |
| CRC-32C software | 2.02 | 1.97 | 1.96 | 4180 |
| CRC-32C instruction (applied) | 18.4 | 11.9 | 10.9 | 750 |
| xxHash3-64, two buffers | 12.4 | 19.0 | 20.3 | 404 |
| memcpy (reference) | 95 | 110 | 84 | 98 |

xxHash was found on the host and measured; it is not used (not a CRC, an extra
dependency, the instruction is fast enough: about 10 % of a core at 4 KiB and
10 Gbit/s). Analysis, coverage options and what UDP's checksum does not cover:
[open_questions/checksum.md](../m0-poc/open_questions/checksum.md).

**Why.** O-022 default; F-009 asked for corruption detection; the measured cost
of the previous bytewise CRC (0.47 GB/s per core on each end, on by default)
was itself a throughput ceiling, to be taken into account by F-013 and A2.

**Applies to.** `wire::crc32c`, `wire::checksum`, `wire::seal`, `wire::parse`,
`config::checksum`, `mdp_peer --config checksum=...`
([docs/protocol.md](../../docs/protocol.md), [docs/config-keys.md](../../docs/config-keys.md)).
Wire change listed in [../m0-poc/p1-refactor/wire-changes.md](../m0-poc/p1-refactor/wire-changes.md).
