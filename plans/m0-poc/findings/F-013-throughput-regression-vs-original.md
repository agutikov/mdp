# F-013 — Current build sends far fewer packets/s than the original

**Reported by the owner (P1a input):** roughly 40 times lower pps than
`mdp-original`.

**Status:** suspected, not measured under controlled conditions. The S1/S9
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
