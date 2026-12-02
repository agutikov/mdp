# Performance issues: full list with proposals (P1a-A2, F-013)

Every place found where the current build spends more than it must, measured
or read, with a proposal each. Companion of [throughput-gap.md](throughput-gap.md)
(the measurements) and [buffer-layout.md](buffer-layout.md) (copies and layout).
**Nothing here is a requirement**: the ids are for citing; "where" says who decides
(parity = fixed in this stage; P5 = candidate for the optimization phase, see
`../p5-optimizations/README.md`; M2/M3 = roadmap; owner = a ruling is needed).
Cited by nothing in the product.

Evidence kinds: **measured** (factor run, `tools/compare_original/run.py`, AC,
release; numbers in throughput-gap section 3), **profile** (perf, user stacks,
`tools/compare_original/profile.py`; share of the thread's samples), **read**
(from the code, not measured). Goodput deltas are against the release baseline
0.327 M msg/s; run-to-run spread of the baseline is about ±3 %.

## Library, sending side

| Id | Where | What costs | Evidence | Proposal | Where decided |
| --- | --- | --- | --- | --- | --- |
| S-1 | `src/mdp/sender_window.cc:5-29`, `:167-176`, `src/mdp/sender_window.h:177-182` | Per message: a `std::map` node in `pending_`, a `std::set` node in `by_deadline_`, then on receipt erase both and insert into `awaiting_` (map) and `awaiting_by_deadline_` (set): 4 heap nodes, 8 tree updates, all under the peer mutex | profile: `on_sent` 40 % of the sender's `mdp-send`, `operator new` 22 % | Ids to one peer are consecutive: keep pending and awaiting state in a ring indexed by `id - base`; keep deadlines in one FIFO per attempt level (every entry of a level has the same timeout, so insertion order is deadline order). O(1), no allocation. Proved by a differential test: old and new window fed the same random event sequence give the same transmissions and events | P5 |
| S-2 | `src/mdp/sender_window.cc:154`, `:163`, `:226`; `src/mdp/peer.cc:155-210` | Every transmission copies the payload's `shared_ptr` (atomic increment and decrement per datagram) | profile: `_M_add_ref_copy` 7 %, `__exchange_and_add` 6 % of the sender's `mdp-send` | Reference the pending entry (valid while the peer mutex is held or the entry is pending) instead of copying the owner; or move it through | P5 |
| S-3 | `src/mdp/sender.cc:247`, `:252` | Each transmission copies the block into the contiguous send slot | read | Two iovecs per datagram, `[header slot][view into the payload]` (buffer-layout section 5) | P5 |
| S-4 | `src/mdp/messaging.cc:89` | `send()` allocates a buffer and a `shared_ptr` control block and copies the caller's bytes, per message | read | Pooled size-class allocation for payloads; optionally `send(buffer&&)` to hand over ownership without the copy (API change) | P5; API: owner |
| S-5 | `src/mdp/sender.cc:394-396`, `src/mdp/receiver.cc:20`, `:30`, `:294`, `src/mdp/stat_counters.h` | About ten atomic read-modify-writes per datagram per side (instance and peer counters) | measured: all counters off +5 % (within about twice the spread); profile: `count_tx` 13 % of the sender's `mdp-send`, `count_rx` 6 % of the receiver's `mdp-recv` | Accumulate in locals per `sendmmsg`/`recvmmsg` batch and publish once per batch keeping the totals-last order, or single-writer counters per thread (relaxed store, no read-modify-write) | P5 |
| S-6 | `src/mdp/sender.cc:355-358` (F-008) | The sender thread sleeps 1 ms when a round sent nothing: latency floor of every confirmation and every first transmission after idle | measured: replacing it with a yield loop **lost 46 %** (the spinning thread takes its CPU and the peer mutex every round, starving the receiver thread) | A wake-up, not a spin: an eventfd or condition variable signalled by `send()` and by the receiver when a confirmation becomes due, with a timeout at `next_deadline()` | P5 (Q-002) |
| S-7 | `src/mdp/sender.cc:435`, `:458` | Each round copies the peer table into a vector of `shared_ptr` (atomic increments per peer per round) | read; negligible at one peer | A versioned snapshot of the peer table rebuilt only on change | P5 |
| S-8 | `src/mdp/sender.cc:235` (O-029) | At most 32 data datagrams per peer per round | measured: 256 per round, no change at one peer | Keep; revisit with many peers (P4 measures fairness) | P4/P5 |
| S-9 | `src/mdp/sender.cc:117-122` | Building a confirmation takes its entries by value, `stable_partition`s them and allocates a word vector per confirmation packet | read | Reuse scratch vectors held in the sender state | P5 |
| S-10 | `src/mdp/peer.cc:114`, `src/mdp/messaging.cc:247`, `src/mdp/receiver.cc:29`, `:77`, `:133`, `:199` | `steady_clock::now()` per message or per datagram | profile (battery run): `__vdso_clock_gettime` 3 % self of the receiver's `mdp-recv` | One time stamp per batch or round | P5 |

## Library, receiving side

| Id | Where | What costs | Evidence | Proposal | Where decided |
| --- | --- | --- | --- | --- | --- |
| R-1 | `src/mdp/receiver_window.cc:23-55`, `:187-243`, `src/mdp/receiver_window.h:217-223` | Per message: a map node in `confirmed_` and a set node in `by_due_` at accept; on delivery a node in `delivered_` and more `by_due_` nodes; `poll()` erases and re-inserts every due entry with its next back-off. With `delivered_repeats` 5 that is about 2 map and 7 set operations per message over its life, under the peer mutex; `classify()` and `accept()` look the id up twice per datagram | profile: `set_due` 36 % of the receiver's `mdp-recv`; `receiver_window::poll` 94 % of the receiver's `mdp-send` | One FIFO per repeat stage (the back-off schedule is the same for every entry, so a stage's entries fall due in insertion order); confirmed and delivered state in a ring indexed by id above the sender's watermark. Differential test as S-1 | P5 |
| R-2 | `src/mdp/receiver_window.cc:187-243`; config `delivered_repeats` (O-025) | Delivered entries are kept and repeated 5 times over 6.2 s (sent at 0, 0.2, 0.6, 1.4, 3.0, 6.2 s): at 0.33 M msg/s about 2 M live entries; the sender ignores about 4.5 entries per message (11.7 M per 8 s run) | measured: `delivered_repeats=0` **+39 %** goodput, receiver RSS 43 MiB instead of 310-390 MiB, socket drops 6-9 k instead of 30 k | Either a cheaper structure (R-1, CPU part only) or a protocol change: a delivered watermark with exceptions (the alternative weighed in O-025), or stop repeating ids the sender has shown it settled. Configuration alone already trades: fewer repeats = more `delivery_timeout` under loss, never a wrong state | P5: removed with the second confirmation (O-036 ruled, Q-014; O-032 superseded) |
| R-3 | `src/mdp/receiver.cc:153`, `src/mdp/receiver_window.cc:128` | A single-block message is copied out of the receive slot; a block of a larger message into the reassembly buffer | read | Block pool and block lists (buffer-layout section 4) | M3 |
| R-4 | `src/mdp/messaging.cc:238` | `receive()` copied every payload a second time although the queue entry owns its buffer | measured: no goodput change (the run is not CPU-bound); one allocation and copy per message less on the application thread | **Fixed in this stage**: moved, not copied (parity: the copy was a leftover, not a feature) | parity |
| R-5 | `src/mdp/context.cc:109-122`, `:124-140` | `deliver()` takes `rx_mutex` and notifies per message; `push_event()` takes `event_mutex` and `notify_all` per event (two events per message at the sender) | measured: notify once per batch, no change at one peer | Hand over per `recvmmsg` batch (append a local batch under one lock, notify once) | P5 |
| R-6 | `src/mdp/peer.h:54`; takers: `src/mdp/receiver.cc:134`, `src/mdp/sender.cc:201`, `src/mdp/messaging.cc:249`, `src/mdp/peer.cc:105`, `:161`, `:214` | One mutex per peer serializes all per-message work of that peer: the receiver thread (data and confirmations), the sender thread (transmissions, confirmations), the application (`send()`, `receive()`). With one peer the library runs one direction at a time | profile: `pthread_mutex_lock` 11 % of the receiver's `mdp-recv`; the receiver's two library threads hold the mutex about 58 % of the run (43 % with `delivered_repeats=0`; throughput-gap section 4) | Split state by owner thread: receiver-owned window state touched only by `mdp-recv`, confirmations due handed to `mdp-send` through a single-producer queue, `send()` through a multi-producer queue drained by `mdp-send`; no shared lock on the per-message path | P5 (threading kept in P1, Q-001) |
| R-7 | `src/mdp/receiver.cc:25`, `src/mdp/peer.cc:305-335` | Peer lookup per datagram: `peer_mutex_` and a `std::map<endpoint>` lookup | profile: `get_or_create_peer` and endpoint compare about 3 % of the receiver's `mdp-recv` | Remember the last peer within a batch (datagrams of one batch mostly come from one address); hash map | P5 |
| R-8 | `src/mdp/receiver.cc:29` | `last_rx_ns` store and a clock read per datagram | read | Once per batch per peer | P5 |
| R-9 | `src/mdp/receiver_window.h:44-70` | `reassembly_budget` takes a mutex per reserve and release (multi-block messages only) | read | Atomic compare-and-swap | P5 |

## Protocol and configuration

| Id | Where | What costs | Evidence | Proposal | Where decided |
| --- | --- | --- | --- | --- | --- |
| P-1 | `src/mdp/context.cc:87`; config `socket_receive_buffer` (16 MiB); host `net.core.rmem_max` (4 MiB) | The kernel caps the requested 16 MiB at 8 MiB (twice `rmem_max`) without a word; 8 MiB holds **3640** datagrams of 1044 bytes (2304 bytes of accounting each, measured), fewer than the peer's 4096 outstanding messages, so bursts overflow the socket (1.2 % of datagrams, `RcvbufErrors`) and every loss holds a window slot for at least the 200 ms retransmission timeout (confirmation p99 218 ms) | measured: `--outstanding 1024` no drops, +5 %; 16384: -57 %, 16 % retransmitted | (a) The library reads the buffer size back after setting it and warns when it got less, and reports the effective size in the stats (detect, warn loudly); (b) the owner may raise `rmem_max` (command in the report); (c) receiver-advertised window in confirmations = flow control | (a) built in P1a (O-033, Q-012); (b) owner; (c) M2 |
| P-2 | config `packet_retransmission_timeout` 200 ms, fixed | One loss costs a slot 200 ms; no RTT estimate | measured (battery run): 20 ms is worse (spurious retransmissions under load) | RTT-based timeout (smoothed RTT and variance) | M2 |
| P-3 | config `heartbeat_interval` | Heartbeats carry the watermark | measured (battery run): 10 ms instead of 100 ms -20 % | Keep the default | - |
| P-4 | wire format, entries | 8 bytes per message received plus 8 per delivered repeat in confirmations; the sender looks each one up | measured with R-2 | Range entries (first id, count) for runs of consecutive ids | owner (wire change), P5 |
| P-5 | config `checksum` (Q-009) | CRC-32C over every datagram when on | measured: on -4 % at 1 KiB; default off | Keep (decided in A5) | - |

## Test peer and benchmark

| Id | Where | What costs | Evidence | Proposal | Where decided |
| --- | --- | --- | --- | --- | --- |
| A-1 | `src/peer/runner.cc:258-264` | Default `--outstanding` 4096 for `iops` exceeds what the receiver's socket holds on this host (P-1); the peer's JSON does not show socket drops | measured | Report the kernel's `RcvbufErrors` delta in the summary; size or document the default against the buffer | P5 / peer |
| A-2 | `src/peer/payload.cc:112-160` | Software CRC-32 (slice-by-8) over every payload when building and verifying, about 0.5 µs per KiB per side | measured: `--no-verify` is **slower** (-6 %): lighter application threads send burstier traffic and lose more at the socket (37 k drops instead of 32 k), evidence that the run is loss-bound, not CPU-bound | Hardware CRC-32C as in the library | P5 / peer |
| A-3 | `src/peer/runner.cc:171-177` | Pending messages in `std::map<peer, unordered_map<id, record>>`, insert and erase per message, plus the early-event map | read | Ring indexed by id per peer | P5 / peer |
| A-4 | `src/peer/runner.cc:481`, `:568-575`, `:743` | Timed waits (2 ms event poll, 1 ms window wait, 2 ms receive) on the closed-loop path | read | Waits on notification only; timeouts only as a safety net | P5 / peer |
| A-5 | `meson.build` (default was `buildtype=debug`) | A debug build is 8 times slower than release (0.041 against 0.327 M msg/s); the original barely notices (0.93 against 0.91 Mpkt/s), so the owner's 40 times was mostly the build type | measured | Benchmarks build release through `tools/bench_build.sh`; the repository default is release (O-034, Q-011) | done |

## Host and measurement

| Id | What | Evidence | Proposal |
| --- | --- | --- | --- |
| K-1 | Power: on battery with the power-saver profile every number is about 3.6 times lower (0.09 against 0.33 M msg/s) and ratios shift | measured both | Measure on AC with the performance profile; the scripts print AC state, platform profile, governor and EPP |
| K-2 | `net.core.rmem_max` 4 MiB caps the socket buffer (P-1) | measured | Owner: `sudo sysctl -w net.core.rmem_max=33554432 net.core.wmem_max=33554432` for runs that should not be limited by it; results are labelled with the value |
| K-3 | On loopback the receive path runs in the sender's softirq; per-thread CPU misses it | read | Per-CPU busy from `/proc/stat` (done in `run.py`) |
| K-4 | `kernel.perf_event_paranoid` 2: no kernel stacks in the profiles | observed | Owner: `sudo sysctl kernel.perf_event_paranoid=1` before the next profile |
| K-5 | No segmentation offload: one skb per datagram on both sides | probe (buffer-layout H4) | UDP GSO/GRO with `[header][block]` iovec pairs | 
| M-1 | The original's per-second rates included the receiver's partial first interval: the "7 % loss" in `../findings/reference-original-numbers.md` was that artifact; the kernel counts no drop | measured | Fixed in `tools/witnesses/reference/run.sh`, note corrected |

## The original, for completeness

Its own costs, not inherited: the original receiver's sender thread scans every
pending confirmation each round and reads the clock per entry
(`clock_gettime` 60 % of that thread's user samples, profile). Its speed
comes from doing no per-message bookkeeping and no reliability (F-002, F-003).
