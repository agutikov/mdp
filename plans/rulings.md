# Owner's rulings

In the owner's words, binding until the owner revises them. Source:
`ideas/ideas_phase0.md` unless noted. Decisions in `decisions/` cite these.

| Id | Ruling (quote) |
| --- | --- |
| R-1 | "Measurement first, optimization second. Preserve the existing protocol design, threading model and networking backend throughout the preliminary PoC." |
| R-2 | "No performance optimizations at this stage." (Phase 1) |
| R-3 | "Start with single-parameter sweeps rather than the full Cartesian product." |
| R-4 | "Use repeated runs, warm-up periods, identical CPU budgets and controlled network settings." |
| R-5 | "Preserve only improvements supported by measurements." (Phase 5) |
| R-6 | "Only local, measurable implementation improvements without architectural or protocol changes." (Phase 5) |
| R-7 | Out of scope for the PoC: "`io_uring`, AF_XDP, DPDK and RDMA. Seastar, coroutines and alternative execution models. Major multithreading redesign and shared-nothing architecture. Full zero-copy architecture. New congestion-control algorithms. Protocol redesign. Production readiness. Ceph integration." |
| R-8 | "Implementing minimal application-level delivery and reliability verification is essential before treating the current throughput measurements as reliable-message goodput." |
| R-9 | "Identify crossover points, bottlenecks and protocol limitations before changing the implementation." (Phase 4) |
| R-10 | From `ideas/ideas.md` §10: MDP "не обязан превосходить существующие протоколы по всем метрикам" — each hypothesis is tested separately; a negative result is a result. |
| R-11 | The owner's working approach applies, kept as the standing rules in [`../CLAUDE.md`](../CLAUDE.md) (owner pushes; nothing starts without the owner's word; no time estimates; writes confined to the project). |
| R-12 | "use spdlog for logging without hand-made logger" (during P1, after S4) |
| R-13 | "Don't use std::vector as buffer for raw data, vector is a vector of elements: numberst, structs, etc. use custom plain buffers classes or std::span where possible" (during P1-S6) |
| R-14 | (P1a) "mdp_peer auto bind to 0.0.0.0, auto select port starting from 9000" |
| R-15 | (P1a) "use libraries for utilities, like: spdlog, CLI11 for cmdline options parsing, Glaze for JSON config, report and other formatting, Boost.Asio, other Boost libs" |
| R-16 | (P1a) "realistic options for MTU are 1500 and 9000, and payload size 1KB, 4KB, 8KB, others don't make sense I think. max_message_size should be calculated from packet size - min is 1024*1024*8=8MiB, max is 8*1024*8*1024*8=512MiB" (a proposal with open points — ledger O-021) |
| R-17 | (P1a) Design intent of the buffer layout: "the idea of 2-iovec buffers was to have separate header and payload, so no tail fields allowed, no checksums in the end; payload is pure data, e.g. 4KB block device data, it may go then directly into SSD" |
| R-18 | (after P1a) The protocol's goals, in priority order, kept verbatim in `ideas/goals.md`: "1. Maximal througput with independent parallell small messages delivery. Reliable. Example application - random 4k network disk io. 2. Network degradation tolerance, lost packets means decreased throughput, not stopped communication. Retry only lost packets. Let received packets be delivered. 3. Acceptable bytes/s throughput. Not main goal, TCP can do better in ideal conditions. 4. Acceptable max message size. […] 4MiB for home/office networks (MTU 1500), 64-256MiB for server networks (MTU 9000) 5. Application send/receive ready-to-use messages, not byte streams. 6. Expected application - clusters: software defined storage, databases, distributed data-intensive applications." |
| R-19 | (after P1a) "Yes, 4 KiB request/response become the primary workload" (recorded as Q-013) |
| R-20 | (after P1a) "In general - plan all proposed changes and additions" (the work items of `protocol-goals.md`) |
| R-21 | (after P1a, on O-036) "Of course message delivered does not mean the other side processed it. It means only that sender can release message buffer. On application level meaning of "message delivered" meaning depends on application protocol semantic, e.g. request-response is one case, pub-sub another, etc; e.g. if pees are sending streams of idempotent updates to each other there is no responses in normal meaning ; Application need "delivered" signal because it holds allocated memory of the message, it has to know when it can free or reuse the buffer." |
| R-22 | (after P1a) "General ruling - we are optimizing throughput, if we can make some machinery cheaper - do it." (P5 is read with it: R-6's limits give way where machinery can be made cheaper; R-5 still keeps only what measurements support) |
| R-23 | (after P1a, on O-037) "O-037: yes, add to M0; more than that - datagram larger than MTU is not a warning, it is error, we can't proceed delivering corrupted data when already know it." |
| R-24 | (after P1a, O-036) "O-036: yes, remove it, received_by_peer is delivered, and I explain why - in contrast to kernel TCP/IP stack (that confirms when message is in kernel socket buffer)  MDP confirms when message is already in application memory, we would not lose it without a bug, crash or restart, so it is "delivered" to the application. Delivering from library to application doesn't make sense because it is already part of processing. Yes, application can drop the message, but it is it's own responsibility to read and process all messages from MDP library." (recorded as Q-014) |
| R-25 | (after P1a, O-038) "O-038: agree with defaults" (closing notice, linger until the peers' watermarks show the last confirmations, two timeouts: P2-S5c) |
