# **MDP — Preliminary Proof of Concept**

**Objective:** Evaluate the performance, reliability, scalability and packet-loss resilience of the existing [MDP implementation](https://github.com/agutikov/mdp?utm_source=chatgpt.com), compare it against TCP and UDP baselines, and identify its performance potential through minimal, isolated optimizations.

**Principle:** Measurement first, optimization second. Preserve the existing protocol design, threading model and networking backend throughout the preliminary PoC.

## **Phase 1 — Minimal refactoring and instrumentation**

- Tag the current implementation as the original baseline.
- Split `src/mdp/mdp.cc` into logical components: protocol, peer state, sender, receiver, configuration and statistics.
- Encapsulate global/static state into an MDP instance.
- Introduce a minimal library API for sending, receiving, confirmations, configuration and lifecycle management.
- Move synthetic traffic generation from the library into `mdp_peer`.
- Implement missing retransmission and duplicate detection functionality required for reliable delivery verification.
- Support messages larger than MTU through fragmentation and reassembly.
- Extend `mdp_peer` with configurable message size, transmission rate, multiple destinations, test duration and CPU affinity.
- Introduce configurable logging levels and machine-readable statistics (CSV/JSON).

**No performance optimizations at this stage.**

## **Phase 2 — Metrics and correctness**

| Category          | Metrics                                                                      |
| ----------------- | ---------------------------------------------------------------------------- |
| Throughput        | TX/RX packets/s, messages/s, bytes/s                                         |
| Goodput           | Unique application messages and payload bytes delivered per second           |
| Latency           | One-way delivery, confirmation time, RTT                                     |
| Tail latency      | p50, p95, p99, p99.9, max                                                    |
| Reliability       | Lost, retransmitted, duplicated, reordered and undelivered packets/messages  |
| Recovery          | Retransmission latency, retry count, recovery time                           |
| Protocol overhead | Headers, confirmations, heartbeats, retransmissions                          |
| Resources         | CPU utilization per thread, RSS, allocations, queue sizes                    |
| CPU efficiency    | Cycles/message, cycles/byte, instructions/message, messages/sec/core         |
| Kernel            | Socket drops, syscall frequency, context switches, batch sizes               |
| Stability         | Throughput variance, stalls, per-peer fairness                               |
| Internal state    | Pending transmissions, confirmations, incomplete messages, `ccmid`, `pccmid` |

Verify payload integrity, unique message delivery, bounded memory consumption and eventual completion after stopping traffic generation.

## **Phase 3 — Benchmark infrastructure**

Automated and reproducible benchmark suite using Python or shell scripts, `iperf2`, `tc netem`, `taskset`, `perf`, `pidstat`, `ss` and `nstat`.

| Parameter       | Test values                                                           |
| --------------- | --------------------------------------------------------------------- |
| Protocol        | TCP, raw UDP, batched UDP, MDP                                        |
| TCP buffer      | 64 B – 128 KiB                                                        |
| Message size    | 64 B, 128 B, 256 B, 512 B, 1 KiB, 4 KiB, 16 KiB, 64 KiB, 1 MiB, 4 MiB |
| Network MTU     | 576, 1500, 9000, 65536                                                |
| Packet loss     | 0%, 0.001%, 0.01%, 0.1%, 0.5%, 1%, 5%, 10%, 25%, 50%, 75%, 90%        |
| RTT             | Native, 0.1, 0.5, 1, 5, 10, 50 ms                                     |
| Peer count      | 1, 2, 4, 8, 16, 32, 64                                                |
| CPU cores       | 1, 2, 4, 8, unrestricted                                              |
| Socket buffers  | 128 KiB, 1 MiB, 4 MiB, 16 MiB                                         |
| Topology        | 1:1, N:1, 1:N, N:N                                                    |
| Traffic pattern | Unidirectional, bidirectional, request-response                       |
| Offered load    | 10%, 25%, 50%, 75%, 90%, 100%, overload                               |
| Offloading      | GSO/TSO/GRO enabled and disabled                                      |
| Environment     | Loopback, veth/network namespaces, physical network                   |

Additional scenarios: packet duplication, reordering, burst losses, temporary network outages, peer failure and reconnection, heterogeneous network conditions.

Use repeated runs, warm-up periods, identical CPU budgets and controlled network settings. Start with single-parameter sweeps rather than the full Cartesian product.

## **Phase 4 — Unoptimized baseline evaluation**

- TCP and UDP baseline using `iperf`.
- Raw UDP baseline using `sendmmsg/recvmmsg`.
- TCP message-oriented baseline with framing and batching.
- MDP throughput versus message size and MTU.
- MDP throughput versus packet loss and RTT.
- Latency-throughput curves.
- CPU and peer scalability.
- Recovery and reliability under adverse network conditions.
- CPU, memory and allocation profiling.
- Publish baseline results, raw measurements and reproducible benchmark commands.

Identify crossover points, bottlenecks and protocol limitations before changing the implementation.

## **Phase 5 — Minimal isolated optimizations**

Only local, measurable implementation improvements without architectural or protocol changes.

| Area                  | Optimization candidates                                             |
| --------------------- | ------------------------------------------------------------------- |
| Peer lookup           | `std::map`, `std::unordered_map`, flat hash maps, radix/prefix trie |
| Message ID lookup     | `std::map`, JudyL, radix trie, B-tree                               |
| Confirmation tracking | Judy1, bitmaps, interval sets, sliding-window bitsets               |
| Queues                | `std::list`, `std::deque`, vector-based queues, ring buffers        |
| Allocators            | glibc malloc, jemalloc, tcmalloc, mimalloc                          |
| Memory management     | `std::pmr`, object pools, buffer reuse, preallocation               |
| Memory copies         | Eliminate unnecessary copies, reuse `iovec` buffers                 |
| Ownership             | Reduce unnecessary `shared_ptr` copies and reference counting       |
| Synchronization       | Reduce lock scope, unnecessary locking and atomic operations        |
| Batching              | Tune existing `sendmmsg/recvmmsg` batch sizes                       |
| Scheduling            | Tune existing sleep intervals and processing budgets                |
| Build configuration   | `-O2`, `-O3`, LTO, `-march=native`                                  |

- Microbenchmark alternative containers and allocators.
- Profile and optimize one bottleneck at a time.
- Repeat the baseline benchmark suite after each change.
- Preserve only improvements supported by measurements.

## **Phase 6 — PoC results**

Deliverables:

- Refactored, instrumented MDP library and configurable benchmark peer.
- Automated benchmark suite.
- Original, unoptimized and minimally optimized performance baselines.
- TCP vs. MDP comparative performance report.
- Throughput, latency, packet-loss resilience and scalability curves.
- Identified bottlenecks and estimated optimization headroom.
- Prioritized roadmap for the next development phase.

## **Out of scope**

- `io_uring`, AF_XDP, DPDK and RDMA.
- Seastar, coroutines and alternative execution models.
- Major multithreading redesign and shared-nothing architecture.
- Full zero-copy architecture.
- New congestion-control algorithms.
- Protocol redesign.
- Production readiness.
- Ceph integration.

**Repository-specific note:** I reviewed the current [`mdp.cc`](https://github.com/agutikov/mdp/blob/master/src/mdp/mdp.cc?utm_source=chatgpt.com), [`mdp.h`](https://github.com/agutikov/mdp/blob/master/include/mdp.h?utm_source=chatgpt.com), [`mdp_peer`](https://github.com/agutikov/mdp/blob/master/src/peer/main.cc?utm_source=chatgpt.com) and [`TODO.md`](https://github.com/agutikov/mdp/blob/master/TODO.md?utm_source=chatgpt.com).

The existing implementation already uses batched socket I/O, but the application delivery queue insertion is commented out, traffic generation resides inside the library, and multi-packet messages are listed as unfinished. Consequently, implementing minimal application-level delivery and reliability verification is essential before treating the current throughput measurements as reliable-message goodput. The exact remaining retransmission functionality still requires verification.

