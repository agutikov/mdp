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
| R-11 | Process rulings from `../process-playbook.md` apply (owner pushes; nothing starts without the owner's word; no time estimates; writes confined to the project). |
| R-12 | "use spdlog for logging without hand-made logger" (during P1, after S4) |
| R-13 | "Don't use std::vector as buffer for raw data, vector is a vector of elements: numberst, structs, etc. use custom plain buffers classes or std::span where possible" (during P1-S6) |
| R-14 | (P1a) "mdp_peer auto bind to 0.0.0.0, auto select port starting from 9000" |
| R-15 | (P1a) "use libraries for utilities, like: spdlog, CLI11 for cmdline options parsing, Glaze for JSON config, report and other formatting, Boost.Asio, other Boost libs" |
| R-16 | (P1a) "realistic options for MTU are 1500 and 9000, and payload size 1KB, 4KB, 8KB, others don't make sense I think. max_message_size should be calculated from packet size - min is 1024*1024*8=8MiB, max is 8*1024*8*1024*8=512MiB" (a proposal with open points — ledger O-021) |
| R-17 | (P1a) Design intent of the buffer layout: "the idea of 2-iovec buffers was to have separate header and payload, so no tail fields allowed, no checksums in the end; payload is pure data, e.g. 4KB block device data, it may go then directly into SSD" |
