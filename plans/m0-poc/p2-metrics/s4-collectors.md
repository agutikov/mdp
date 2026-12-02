# P2-S4 — Process and kernel collectors

**Goal.** Resource, CPU-efficiency and kernel metrics are collected by small tools with self-tests; a missing source is reported "unavailable (reason)", never zero.

## Work

1. `tools/collect/` (python3 stdlib): per-thread CPU from `/proc/<pid>/task/*/stat` (names `mdp-send`, `mdp-recv`, `peer-*`), RSS/peak (`/proc/<pid>/status`), context switches, minor/major faults, socket drops and errors (`/proc/net/udp` drops column, `nstat` `UdpRcvbufErrors`, `UdpSndbufErrors`, `UdpInErrors`, `UdpNoPorts`), IP fragmentation counters, softirq/NET_RX shares, queue sizes (`ss -uamn` Recv-Q/Send-Q).
2. cycles/instructions/cache-misses via `perf stat -p` when permitted (`perf_event_paranoid`); otherwise "unavailable" with the sysctl and the command the owner can run (host rules: not run by us).
3. Allocation counting: a test-build counting allocator (`-Dcount_allocs=true`) exposing allocations and bytes per message; release builds untouched.
4. Environment fingerprint recorder (also used by P3): kernel, CPU model, SMT, governor, turbo, NIC/MTU/offload flags, build type and flags, git commit and dirty flag, `lo` qdisc.
5. Syscall batch fill from library counters (datagrams per `sendmmsg`/`recvmmsg`); derived metrics: messages/s/core, cycles/message, cycles/byte, instructions/message.
6. Output merged into the run summary (P2-S6 schema).

## Files in scope

`tools/collect/`, `src/mdp/` (allocation counter hook), `tests/collect/`.

## Exit criteria

- Self-tests: a pinned busy thread reads ~100 % of its core, an idle one ~0 %; a socket-buffer-overrun test shows the drop counters moving; a missing tool produces "unavailable" (simulated by `PATH` manipulation in the test).
- Fingerprint script output committed as an example; the governor is read, never changed.

## Sweeps after the last edit

Gate; collectors run once against a real peer pair on loopback (output pasted).
