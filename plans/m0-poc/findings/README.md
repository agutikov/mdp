# Findings

Read-only audit of the original code (tag `mdp-original`, see Q-004), taken
from reading `src/mdp/mdp.cc` and `src/peer/main.cc`. **Status of every row is
in the table.** P1-S1 turns each into *confirmed (witness)* or *refuted (probe)*.
Kind is one of: bug, unfinished feature, design limit, performance. A finding
is not a requirement; the stage briefs say what is built.

| Id | Topic | Kind | Status |
| --- | --- | --- | --- |
| [F-001](F-001-watermark-stub.md) | Watermark uses max, not min-pending | bug | fixed in P1-S6, regression ([regressions.md](regressions.md)); witness `tools/witnesses/F-001` |
| [F-002](F-002-no-data-retransmit.md) | Data is never retransmitted | unfinished feature | done in P1-S6; witness `tools/witnesses/F-002` |
| [F-003](F-003-no-delivery-queue.md) | Received messages are dropped, not queued | unfinished feature | done in P1-S6; witness `tools/witnesses/F-003` |
| [F-004](F-004-single-packet-only.md) | Only single-packet messages | unfinished feature | confirmed (`tools/witnesses/F-004`); implemented in P1-S7 |
| [F-005](F-005-unchecked-lengths.md) | Sizes from the wire are not checked against bytes received | bug | fixed in P1-S6, regression ([regressions.md](regressions.md)); witness `tools/witnesses/F-005` |
| [F-006](F-006-global-state.md) | Process-global state; load generator inside the library | design limit | confirmed (`tools/witnesses/F-006`) |
| [F-007](F-007-peer-lifecycle.md) | Peers never removed; created by any packet | design limit | confirmed (`tools/witnesses/F-007`) |
| [F-008](F-008-sender-loop.md) | Sender thread sleeps 1 ms when idle; error handling spins | performance | confirmed: latency floor (`tools/witnesses/F-008`); error spin not reproduced |
| [F-009](F-009-wire-format.md) | Host-endian header, unused CRC, no version | design limit | confirmed (`tools/witnesses/F-009`) |
| [F-010](F-010-confirmation-queue.md) | Confirmation bookkeeping quirks | design limit | refuted: duplicate confirmed again, queue never empty (probe `tools/witnesses/F-010`) |
| [F-011](F-011-zero-size-memcpy.md) | Zero-size data message calls `memcpy(nullptr, ..., 0)` | bug | fixed in P1-S6, regression ([regressions.md](regressions.md)); witness `tools/witnesses/F-011` |
| [F-012](F-012-restarted-sender-rate-zero.md) | Second sender run against the same receiver drops to rate 0 | bug | fixed in P1a-A3b (incarnation in every confirmation, Q-008), regression ([regressions.md](regressions.md)); witness `tools/witnesses/F-012` |
| [F-013](F-013-throughput-regression-vs-original.md) | Current build far below the original in packets/s | performance | explained in P1a-A2: build type (debug 22.7×), release 2.8× from reliability bookkeeping and socket-buffer loss ([throughput-gap.md](../open_questions/throughput-gap.md)); one parity fix, the rest P5 / owner (O-032) |
| [F-014](F-014-retransmitted-share.md) | `retransmitted_bytes_share` of `mdp_peer` reads near zero under its own drop filter | bug | fixed in P2-S3 (the library counts retransmitted bytes before the filter), regression ([regressions.md](regressions.md)); witness `tools/witnesses/F-014` |
| [F-015](F-015-delivered-count.md) | `tx_delivered_confirmed` of `mdp_peer` counts every delivered confirmation (end marker too), not only load messages | bug | confirmed (`tools/witnesses/F-015`), open: goes away when the delivered confirmation is removed (Q-014, P5) |
| [F-016](F-016-restart-test-deadline.md) | `test_restart` failed under ASan/UBSan and TSan on this host: a 20 ms retransmission timeout made the sender give up messages in a slow build | test sensitivity | fixed in P2-S2, regression ([regressions.md](regressions.md)); test `tests/test_restart.cc` |
| [F-017](F-017-responder-cpu-per-message.md) | `cpu_ns_per_msg` (and `cpu_ns_per_byte`) of a `reqresp` responder do not count the responses it sends: twice the defined value | bug | fixed at the start of P3 (the responses are in the count), regression ([regressions.md](regressions.md)); witness `tools/witnesses/F-017` |
| [F-018](F-018-decided-counters-check-bound.md) | The check `decided_counters_consistent` allows 2 decided-but-unsent datagrams at the end of a run, a pair's idle batch; with three peers (`three_to_one`) a stop inside a batch leaves more: fails in about one run in seven under ASan | test sensitivity | fixed in P2-S7, regression ([regressions.md](regressions.md)); check `tests/metrics/metric_checks.py` |
| [F-019](F-019-shim-duration-unit.md) | The runner starts `tools/udp_shim.py` with `--duration 34s`; the shim reads plain seconds: every `loss_via = shim` sweep failed at the start of each run | bug (benchmark process) | fixed in P3-S6 (the plan passes plain seconds), regression ([regressions.md](regressions.md)); witness `tools/witnesses/F-019` |
| [F-020](F-020-shim-overrun-raw-udp.md) | Raw UDP rows of `loss_wide_shim` (unpaced sender, Python shim) fail by timeout: the shim is overrun and the receiver's drain ends after the runner's limit | design limit (sweep) | confirmed (`tools/witnesses/F-020`), open: parked for the owner; found by P3-S6 |
| [F-021](F-021-oneway-flood-memory.md) | The receiver of a one-way 64 B flood fails `bounded_memory` after a few seconds (4 s: 149 MiB against a bound of 115 MiB); the `unoptimized` iops rows of the runner are left out of the report | check sensitivity (the verdict's bound) | fixed in P3-S6 follow-up (the verdict explains the confirmation entries and judges the high-water mark of the gauges), regression ([regressions.md](regressions.md)); witness `tools/witnesses/F-021` |
| [F-022](F-022-oneway-library-noise.md) | The library's one-way 1 KiB point of `msgsize_iops` varies 21 % over nine repeats (sweep limit 10 %); the CPUs' frequency explains a third | performance (noise of the system measured) | confirmed (`tools/witnesses/F-022`), open: understood in part; found by P3-S6 |
| [F-023](F-023-stop-sequence-tsan-flaky.md) | `context::stop()` leaves its network loop because `quiescent()` was true and asks it again for its answer: the second answer can be false, so `stop()` returns false after a clean network part; `stop_sequence` fails in about one run in thirty under TSan | bug (library, the return value of `stop()`) | confirmed (`tools/witnesses/F-023`), open: filed in P3-S7, not fixed (O-098) |
| [F-024](F-024-stop-drains-one-ms-sleep.md) | `reliable` (`stop_drains`) failed in about half the runs of the ASan build on a busy host: the test ordered `stop()` and a `send()` by a 1 ms sleep | test sensitivity | fixed in the F-021 follow-up, regression ([regressions.md](regressions.md)); test `tests/test_reliable.cc` |
| [F-025](F-025-oracle-received-before-sent.md) | The oracle of the lossy tests reports "received a message that was never sent" when the receiving thread takes a message before the sending thread has recorded the id `send()` returned (`large`, once in the gate of the P3 close) | test sensitivity | found in the P3 close; fix follows |
