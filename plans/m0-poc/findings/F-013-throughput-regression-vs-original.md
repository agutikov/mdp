# F-013 — Current build sends far fewer packets/s than the original

**Reported by the owner (P1a input):** roughly 40 times lower pps than
`mdp-original`.

**Status:** explained in P1a-A2
([throughput-gap.md](../open_questions/throughput-gap.md)): the 40 times was
mostly the build type (debug: 22.7 times; the original is as fast in debug as
in release); at `buildtype=release` the current build delivers 0.33 M verified
1 KiB messages/s against the original's 0.9 M datagrams/s (2.8 times). The
remaining gap is per-message reliability bookkeeping in node-based containers
under one per-peer mutex, and socket-buffer loss of the 4096-message closed loop
with a 200 ms retransmission timeout; delivered-entry repeats are the largest
single factor (+39 % when off, O-032). Not a wrong answer. One parity fix made
(`receive()` moves instead of copying); the rest is listed for P5 and the owner in
[performance-issues.md](../open_questions/performance-issues.md).

**Witness:** `tools/compare_original/run.py` (output `tools/compare_original/result.txt`).

**Status before P1a-A2:** suspected, not measured under controlled conditions. The S1/S9
reference numbers of the original are packets/s on the wire, not goodput
(Q-003); the current build now does per-message bookkeeping the original did not,
so some drop is expected — the question is how much, and where.

**Candidate causes (hypotheses only; profile before believing any):**
- software CRC-32 over every datagram (default `checksum=crc32`; per-byte table
  code is far slower than the NIC/loopback path);
- per-message allocation + copy into `mdp::buffer`, `shared_ptr`, map insertion in
  the sender window, lock per message;
- per-round budget (≤ 32 data datagrams per peer per round) with the sender
  thread's round structure and its 1 ms idle sleep (F-008);
- spdlog macro cost on hot paths; stats atomics per datagram;
- retransmission timers firing needlessly (no flow/congestion control: spurious
  retransmits seen in tests at 0 % loss with a 10 ms RTO);
- open/closed-loop pacing or the peer's own generator (`--rate max`, outstanding);
- debug build type (`buildtype=debug` is the meson default of this repo!).

**Witness to build.** Same machine, governor and pinning for both builds;
`buildtype=release` for both; `mdp_peer` (current) vs original peer, 1:1, 1 KiB,
`--rate max`; report sender-side and receiver-side packets/s, CPU per thread and
`perf` top symbols; then toggle `checksum=off`, then build type, one at a time.

**Disposition.** Q-002 (no optimization in P1) forbids tuning, but a regression
against the original that the owner calls a bug is investigated; fixes that only
restore parity are allowed, anything beyond waits for P5.
