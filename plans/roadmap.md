# Roadmap after M0 (outline only)

Brief on purpose: M0's report decides what is worth doing. Source: `ideas/ideas.md`
(§5 work packages WP1–WP11, §6 hypotheses H1–H10, §7 versions, §11 priorities).
Items here are proposals from the owner's ideas, not commitments; M0 open
items are added at its close. Each milestone gets a README (goal, scope, exit
criteria) only when the owner says "create it".

| Milestone | Idea version | Goal | Main WPs | Exit in one line |
| --- | --- | --- | --- | --- |
| M1 | v0.1 Reference protocol | Written spec + state machines + deterministic simulator; single-packet reliability and ACK-of-ACK proven | WP1, WP2.1–2.10, WP8 (simulation, property tests, TLA+/PlusCal for ACK-of-ACK watermark) | Spec v1; simulator reproduces every M0 finding; model-checked watermark GC |
| M2 | v0.2 Complete message transport | Full lifecycle: cancellation/expiry, sessions and restart, flow and congestion control, public API | WP1.5–1.12, WP2.11–2.15, WP3, WP7 | Documented API; behaviour under overload bounded |
| M3 | v0.3 High-performance datapath | Buffer ownership, memory pools, iovec chains, batching, GSO/GRO | WP4, WP5 (POSIX optimized) | cycles/message down by measured amount vs M0 optimized |
| M4 | v0.4 Alternative I/O backends | Backend interface; io_uring, TX zero-copy, then AF_XDP/DPDK | WP5 | Same tests pass on every backend; backend benchmark |
| M5 | v0.5 Multicore | Thread-per-core, peer sharding, NUMA, message priorities | WP6, WP3.8–3.14 | Near-linear scaling until a shared resource saturates (H7) |
| M6 | v0.6 Comparative research | SCTP, QUIC, Homa, Aeron, ENet/KCP, msgr2 comparisons; regression framework; report | WP9, WP10 | Technical report; perf-regression tracking in CI nightly |
| later | v1.0 | Stable API and wire format, security hardening, compatibility tests, packaging | WP11 | Release |

Standing inputs: independence from Ceph/Seastar (Ceph is a validation target,
not the goal); security considered in wire design from M1 even if implemented
in M2+; the ideas' success criteria (engineering / performance / research).

## Items from the protocol goals

Planned in [protocol-goals.md](protocol-goals.md) (owner's goals
[ideas/goals.md](ideas/goals.md), R-18, R-20; primary workload Q-013). One wire
revision in M1 carries the protocol parts.

| Item | Placed in | Note |
| --- | --- | --- |
| W-1 in-flight limit independent of the oldest unconfirmed message (watermark with exceptions) | M1 design, M2 | P4-S7 targeted row |
| W-2 timeout from the round trip; gap entry for early retransmission | M1, M2 (WP2.3) | carries the NACK row below |
| W-3 small messages not queued behind large ones (sender scheduling) | P5 (O-037 ruled, R-23); priorities M5 | Q-013 mixed row |
| W-4 one confirmation per message: `received_by_peer` is "delivered", the second confirmation removed | P5 | O-036 ruled, Q-014 |
| W-5 range entries in confirmations | M1, M2; P5 under R-22 if still costly after W-4 | performance-issues P-4 |
| W-6 per-message cost of the implementation | P5, then M3/M5 | O-032 |
| W-7 flow control (credit; receiver-driven grants for incast weighed) | M1, M2 (WP3.1-3.2) | carries the flow-control rows below |
| W-8 congestion control | M2 (WP3.5 on) | out of M0 (R-7) |
| W-9 datagram larger than the MTU is an error (R-23) | P2-S5b; discovery M2 (WP1.12) | O-037 ruled |
| W-10 request/response in the API | M2 (WP7) | |
| W-11 lanes: several contexts per node, key-to-lane helper | M2 API or M5 (WP6) | P4-S6 side-by-side pairs |
| W-12 application header as a third iovec | M3 | Q-010 item 4 |
| W-13 peer admission (connect-only, allow-list) | M2 (WP1.5) | F-007 |
| W-14 memory bounds: per-peer reassembly share, sender bytes, block pool | M2 limits, M3 pool | |
| W-15 no per-transmission copy; GSO/GRO | P5, M3 | Q-010 items 2-3 |
| W-16 measurement of the primary workload | P2-P4, P6 | Q-013 |
| W-17 stop sequence: refuse new peers and ids, finish what was seen, close, let the application drain, drop at the timeout | P2-S5c | owner's idea, O-038 ruled |

## Items absorbed from the former `TODO.md`

Items with a P1 stage are in the stage briefs, not here. These are the ones
that belong after M0 (proposals, not commitments):

| Item (former `TODO.md`) | Placed in | Note |
| --- | --- | --- |
| Iovec-based buffer sequence, refcounted iovecs, custom block allocator with a free list, preallocated buffers | M3 (WP4); layout decided in [Q-010](decisions/Q-010-buffer-layout.md) (block pool, block lists, GSO/GRO pairs, application header) | P5 may try buffer reuse and pools inside the M0 limits |
| Lock-free queues, trie as map | P5 candidate catalogue (queues, lookup); M3 for anything structural | |
| Thread models: total vs per endpoint; single, two, multiple, dynamic thread counts; multithreaded receive handling and sending; multiple ports per instance | M5 (WP6) | Two threads stay through M0 (Q-001) |
| Asynchronous options: asio, coroutines, Seastar, boost fibers, libevent/libuv/libev event loops | M4 (backend interface) and M5 | Out of M0 (R-7) |
| io_uring, DPDK; libaio (`io_submit`) for storage-side I/O | M4 (WP5) | libaio is disk I/O, relevant to the storage workloads below |
| MTU auto-detect | M2 (WP1.12) | M0 takes the packet size from configuration |
| Flow control; request-to-retransmit before the confirmation timeout (NACK) | M2 (WP3.1-3.2, WP2.3) | Out of M0 (no congestion or flow control beyond configured limits) |
| Reconnect, peer id, single peer map keyed by address+port+id; session restart | M2 (WP1.5, WP2.14) | O-004 default: out of M0 |
| Active-peers change feed ("get active peers change after the last call"), active-peers statistics | M2 (WP7) | P1-S5 offers `peers(filter)` and per-peer stats only |
| IPv4/IPv6 initialization | M2 | O-011 |
| Huge object/file transfer patterns (writes with offset; sequence of appends); userspace block device (memory, file) and flat filesystem (memory, directory) benchmarks | M6 (comparative and application benchmarks) | O-012 |

## Open items moved up from P1 (closed)

| Item | Placed in | Note |
| --- | --- | --- |
| Flow and congestion control; spurious block retransmissions at 0 % loss | M2 (WP3) | open question `no-flow-control`; P4 measures the cost |
| Sender memory limit in bytes | M2 | `sender-memory-bytes` |
| Re-request of blocks the sender counts as confirmed after the receiver released a partial message | M1 (spec and simulator) | `reassembly-release` |
| Implement or drop `peer_start_heartbeat_timeout`, `max_confirmation_delay` | P1a / M1 | `reserved-config-keys` |
| Wake-up instead of the 1 ms idle sleep of the sender | P5 candidate | F-008 |

## Open items moved up from P2 (closed)

| Item | Placed in | Note |
| --- | --- | --- |
| A final notice at the socket close carrying the highest id seen, so that when both ends stop at once the other end ends the ids above it as refused at once (today: its network budget, then `timeout`) | M1 wire revision (with W-17's notice); a P5 change only by the owner's word | O-059, default: leave as is; [stop-sequence-design.md](m0-poc/open_questions/stop-sequence-design.md) |
| The delivered confirmation and its best-effort events (`delivered_repeats`, `delivery_timeout`) removed | P5 (W-4, Q-014) | closes F-015 and the `lossy-heavy-delivered-events` observation |
| A summary field for CPU per request | P4 candidate (the report computes it, O-084) | the responder's `cpu_ns_per_msg` counts its responses since the F-017 fix |
| Hardware counters that include the kernel; per-core-type counts (P and E cores) | owner: `perf_event_paranoid` (O-046); collectors | the counts of a hybrid CPU are added today |
| One-way latency across hosts (a common clock) | M2 | O-006; same-host only in M0 |
| NIC-level drops, interrupt coalescing and driver queues (loopback has none) | owner's environment (`tools/env`, O-067, O-005), M3 | unavailable in every run so far |
| Path-MTU discovery that adapts, beyond the error | M2 (WP1.12) | W-9 is the error only |
| Allocation counting in a release build (today: a counting `operator new` in a test build, whole process) | M3 (buffer pool, WP4) | O-045 |

## Open items moved up from P3 (closed)

| Item | Placed in | Note |
| --- | --- | --- |
| The environment cycle, `mtu_netns.sh`, the netem read-back and the `performance` profile are the owner's to run; the numbers taken before are orientation only | owner (O-067, O-061, O-089, O-060), before P4-S1 for the profile and P4-S3..S7 for the environment rows | [report](m0-poc/p3-bench-infra/report.md), section 6 |
| Network rows of the matrix (MTU 1500 and 9000 as veth MTUs, RTT, offloads, socket buffers above `rmem_max`, loss by netem, TCP under loss, heterogeneous paths) | P4 after the cycle; until then "not run (environment not confirmed)" | `needs owner hardware` in `tools/bench/sweeps/COVERAGE.md` |
| Physical row and NIC-level counters | owner's hosts (O-005); M3 | `reqresp_outstanding_physical` |
| Raw UDP rows of `loss_wide_shim` fail by timeout (F-020): pace the senders through a calibrated offered load, or let the runner's limit follow the drain | P4 (loss sweeps), owner's choice O-090 | |
| Restart rows are ineligible by construction (O-079); whether P4 judges them by other rules | P4-S7, owner | |
| The noise floor of each point, from more than three repeats (F-022, O-093, O-085) | P4-S1 | replaces the sweep's spread limit |
| A delay flag for `mdp_peer` (no-root RTT row, O-069) and the option that holds one chosen message back (O-074) | P4 plan, peer change only by the owner's word | |
| The `optimized` variant | P5 (tag `mdp-optimized`, O-071) | the parser refuses it before the tag exists |
| `stop()` returns false after a clean network part (F-023): how the stop sequence settles | M1 (stop sequence), O-098; P4 before the gate is relied on | witness `tools/witnesses/F-023` |
| Retention of delivered entries is not capped (O-095) | M1 | F-021 follow-up |

