# P1a report — what changed, what it measures, what stays open

Closes phase P1a (refinements after P1). Written at the end of A2, the last
stage. Every output below was produced by the command above it on the tree of
the closing commits (release build, the repository default since Q-011). Host:
i9-14900HX, Linux 7.3.4, AC power, platform profile `performance`, EPP
`performance`, governor `powersave` (intel_pstate), `lo` qdisc `noqueue`,
`net.core.rmem_max` / `wmem_max` 4 MiB.

## 1. What changed in P1a

| Stage | Result | Where |
| --- | --- | --- |
| A0 | `mdp_peer` options through CLI11, statistics and summary JSON through Glaze, C++23; library survey | `../open_questions/libraries.md`, README dependency table |
| A1 | `mdp_peer` binds 0.0.0.0 and takes the first free port from `--port-base` (9000) | `docs/peer.md` |
| A3, A3b | F-012 fixed: an incarnation of the run in every confirmation; a restarted peer is recognised before eviction | [Q-008](../../decisions/Q-008-incarnation.md), `tests/test_restart.cc` |
| A4 | Size model: `block_size` 1/4/8 KiB, datagram = 20 + block, last block not padded, derived message limit | [Q-007](../../decisions/Q-007-size-model.md), `tests/test_size_model.cc` |
| A5 | Checksum: CRC-32C in the header, hardware instruction, off by default | [Q-009](../../decisions/Q-009-checksum.md) (default; O-022 not yet reviewed), `../open_questions/checksum.md` |
| A6 | Buffer layout design note with probes; recommendation agreed by the owner | `../open_questions/buffer-layout.md`, [Q-010](../../decisions/Q-010-buffer-layout.md), `tools/probe_buffer_layout/` |
| A2 | F-013 explained: controlled comparison, factors, profiles, full list of costs; one parity fix | `../open_questions/throughput-gap.md`, `../open_questions/performance-issues.md`, `tools/compare_original/` |
| rulings at the close | Release is the default build type (O-034); the socket buffer sizes are read back, warned when capped, reported (O-033) | [Q-011](../../decisions/Q-011-release-by-default.md), [Q-012](../../decisions/Q-012-socket-buffer-sizes.md) |

Product changes of A2 and the close: `receive()` hands the payload over
without a copy (`src/mdp/messaging.cc`); `meson.build` defaults to
`buildtype=release`, the gate's sanitizer builds are debug (`run_tests.sh`);
the statistics have an instance-only section `socket` (schema version 8) and
the instance warns when the kernel accepted smaller socket buffers than
configured (`src/mdp/context.cc`, `docs/statistics.md`).

Found while closing: `messages_wait_for_the_peer` in `tests/test_reliable.cc`
asserted zero data retransmissions with a 20 ms retransmission timeout and
failed in about half of the runs under AddressSanitizer, also on the commit
before this work (3 of 6 runs). Its verdict depended on speed; that test now
uses a 2 s timeout (10 of 10 runs pass under ASan), and the check that nothing
is sent before the peer answers is unchanged (`tx_data_packets` stays 0).

## 2. Real examples

### (a) `mdp_peer` with no arguments (A1) and the socket buffer warning (Q-012)

```
$ build/src/peer/mdp_peer        # stopped after 2 s; first 6 lines, time stamps cut
[...] [0.0.0.0:9000] [warning] [context.cc:113] [socket] receive buffer: 16777216 bytes configured, the kernel accepted 4194304 (capped by net.core.rmem_max); datagrams that do not fit are dropped by the kernel, unseen by the statistics
[...] [0.0.0.0:9000] [warning] [context.cc:122] [socket] send buffer: 16777216 bytes configured, the kernel accepted 4194304 (capped by net.core.wmem_max)
[...] [0.0.0.0:9000] [info] [context.cc:284] [context] starting on 0.0.0.0:9000, send/recv buffer 4096/4096KiB (accepted by the kernel)
[...] [0.0.0.0:9000] [info] [context.cc:289] [context] starting receiver thread
[...] [0.0.0.0:9000] [info] [context.cc:293] [context] starting sender thread
mdp_peer uni listening on 0.0.0.0:9000, profile iops, receive only, size 64
```

The two warnings are this host's `rmem_max`/`wmem_max` of 4 MiB against the
default 16 MiB; with the limit raised (Q-012 lists the ways) they disappear.

### (b) The comparison with the original (A2)

```
$ python3 tools/compare_original/run.py --repeats 3
  date: 2026-12-03 00:01:52
  kernel: 7.3.4-3-MANJARO
  cpu: Intel(R) Core(TM) i9-14900HX
  governor: powersave  driver: intel_pstate  epp: performance  no_turbo: 0
  loopback qdisc: qdisc noqueue 0: root refcnt 2
  net.core rmem_max/wmem_max: 4194304 / 4194304
  load average: 0.72 1.87 2.33 2/2166 1125446
  build type: release (original: ['release', '3']; current: ['release', '3'])
  original peer: build/original/build-release/src/peer/mdp_peer
  current peer: build/bench-release/src/peer/mdp_peer
  pinning: original receiver 2,4, sender 6,8; current receiver lib 2,4 app 10, sender lib 6,8 app 12
  current extra args: sender [] receiver []

original #1: sender tx 0.906 Mpkt/s | receiver rx 0.908 Mpkt/s, data 0.908 Mpkt/s | udp rcvbuf drops 0 | cpu2  60% 0.66us cpu4  50% 0.55us cpu6  21% 0.23us c...
current  #1: sender confirmed 0.315 M msg/s, tx 0.320 Mpkt/s | receiver goodput 0.320 M msg/s, rx 0.320 Mpkt/s | retransmitted 1.17% udp rcvbuf drops 30870 r...
original #2: sender tx 0.886 Mpkt/s | receiver rx 0.887 Mpkt/s, data 0.887 Mpkt/s | udp rcvbuf drops 0 | cpu2  63% 0.71us cpu4  45% 0.51us cpu6  47% 0.54us c...
current  #2: sender confirmed 0.319 M msg/s, tx 0.323 Mpkt/s | receiver goodput 0.327 M msg/s, rx 0.327 Mpkt/s | retransmitted 1.20% udp rcvbuf drops 31839 r...
original #3: sender tx 0.926 Mpkt/s | receiver rx 0.922 Mpkt/s, data 0.922 Mpkt/s | udp rcvbuf drops 0 | cpu2  68% 0.73us cpu4  42% 0.45us cpu6   4% 0.04us c...
current  #3: sender confirmed 0.336 M msg/s, tx 0.341 Mpkt/s | receiver goodput 0.337 M msg/s, rx 0.337 Mpkt/s | retransmitted 1.22% udp rcvbuf drops 33918 r...

original mean: sender tx 0.906 Mpkt/s, receiver data 0.905 Mpkt/s (n=3)
current mean:  sender confirmed 0.323 M msg/s, tx 0.328 Mpkt/s, receiver goodput 0.328 M msg/s (n=3)
ratio original receiver data pkt/s / current receiver goodput msg/s: 2.76
```

Taken in A2 on the tree before the closing changes (they add a warning and
statistics fields, no per-packet code); lines cut at 160 characters. Full output
with every run, the debug pair and the factor runs:
`tools/compare_original/result.txt`; analysis: `../open_questions/throughput-gap.md`.

### (c) The buffer-layout probes (A6)

`tools/probe_buffer_layout/run.sh` writes to the drive under the given
directory (O_DIRECT, about 115 MiB per run): **run it only with the owner's
consent**. Output of the run taken in A6 (`build/probe_buffer_layout/result.txt`,
not committed), the UDP part:

```
scatter block 1024, last block 1024: sendmsg 8352 bytes; one recvmsg 8352 bytes (8 datagrams' worth), UDP_GRO size 1044; every header and payload in its own iovec: yes
scatter block 1024, last block 300: sendmsg 7628 bytes; one recvmsg 7628 bytes (8 datagrams' worth), UDP_GRO size 1044; every header and payload in its own iovec: yes
scatter block 4096, last block 4096: sendmsg 32928 bytes; one recvmsg 32928 bytes (8 datagrams' worth), UDP_GRO size 4116; every header and payload in its own iovec: yes
rate block 1024: sendmmsg/recvmmsg batches of 32: 972716 datagrams/s; UDP_SEGMENT trains (up to 32, at most 64 KiB)/UDP_GRO: 8478837 datagrams/s (8.72x)
rate block 4096: sendmmsg/recvmmsg batches of 32: 584900 datagrams/s; UDP_SEGMENT trains (up to 32, at most 64 KiB)/UDP_GRO: 1226134 datagrams/s (2.10x)
MSG_ZEROCOPY on loopback: 4 sends completed, completion notices marked copied: 1
```

The O_DIRECT table is in `../open_questions/buffer-layout.md` section 6.

## 3. Exit criteria

| # | Criterion | State | Evidence |
| --- | --- | --- | --- |
| 1 | `./run_tests.sh` and the heavy suite green on the last commit | met | gate and `meson test -C build --suite heavy` on the closing tree (section 5) |
| 2 | `mdp_peer` starts with no arguments, options through CLI11 | met | example (a) |
| 3 | F-012 and F-013 have a witness and a disposition; the comparison is a committed script with its output | met | F-012: `tools/witnesses/F-012`, fixed (regressions.md); F-013: `tools/compare_original/` and `result.txt`, explained |
| 4 | Size and checksum options match the rulings on O-021/O-022, docs agree | met for O-021 (Q-007); O-022 has no ruling yet, its default stands (Q-009) | generated `docs/config-keys.md` checked by the gate |
| 5 | Design note A6 accepted or revised by the owner | met | O-023 ruled, Q-010 |

## 4. What stays open (moved up to the milestone)

- **O-022** (checksum) and **Q-009**: the default stands until the owner reviews it.
- **O-035**: try `SO_RCVBUFFORCE` first? Not built.
- **F-014** (`retransmitted_bytes_share` of `mdp_peer` near zero under its own
  drop filter): a confirmed wrong answer whose fix in the peer no P1a stage
  covered; it stays open in `../findings/`, proposed for P2 (metrics and
  correctness), which needs the owner's word.
- **P5 input**: `../open_questions/performance-issues.md` (with O-032 ruled:
  delivered repeats stay at 5, structures made cheaper in P5); Q-010 item 2.
- **M2/M3**: flow control and an RTT-based timeout (performance-issues P-1,
  P-2); the receive block pool and GSO/GRO (Q-010).

## 5. How to re-take everything here

```
meson setup build && ninja -C build && ./run_tests.sh
meson test -C build --suite heavy
build/src/peer/mdp_peer
python3 tools/compare_original/run.py --repeats 3          # AC power, performance profile
python3 tools/compare_original/profile.py --which both     # perf per thread; kernel stacks need perf_event_paranoid <= 1
tools/probe_buffer_layout/run.sh DIR                       # drive I/O: owner's consent first
```
