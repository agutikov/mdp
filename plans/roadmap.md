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

Legacy items from `TODO.md` (async frameworks, MTU auto-detect, huge-object
transfer patterns, CRC, userspace-block-device benchmarks) are placed here by
P1-S1 when absorbed.
