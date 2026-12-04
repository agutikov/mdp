# P4 bottlenecks: the ranked list (S8)

State of every number: **orientation only, profile=balanced, governor=powersave** (AC on), loopback, 4 CPUs (2, 4, 6, 8; the many-sender jobs 8), release build with `-g`
(`tools/bench_build.sh`), user-space samples only (`kernel.perf_event_paranoid` 2). Method, jobs, host state and what was not run: [s8-results.md](s8-results.md).
Every folder named below is `results/profiles/<job>/` (`summary.txt`, flame graphs `*.svg` with their `*.folded`, `profile.json`, `command.txt`); a command re-takes it:
`python3 tools/profile/profile.py run <job>` (writes `runs/profiles/<job>/`, git-ignored; `profile.py list` names the jobs). **P5 candidates come from this list only.**

Ranking rule: the measured gain on the S3-S7 rows the item touches, the primary workload (4 KiB request/response, Q-013) first. "Recoverable" is an **estimate**: where a probe measured it
the probe is named; where not, the bound and its evidence are. Classes: *protocol-inherent* (the wire design or a protocol-goals gap), *implementation* (code of the library or the peer), *configuration*
(a key or a harness setting), *harness* (the peer's synthetic traffic, `src/peer/`, not the library).

| Rank | Id | What | Class | Recoverable (estimate) | Rows and findings |
| --- | --- | --- | --- | --- | --- |
| 1 | B-1 | The send thread sleeps 1 ms whenever it has nothing to send: the request/response round trip is two sleeps | implementation | 4 KiB request/response: 2.4 times at 64 open, 8.4 times at 1 open (probe); one-way and 1024 open: none | S3 round trip floor, S6, F-008 |
| 2 | B-2 | Under loss the rate is the retransmission timer: 200 ms against the 1 % of bytes resent | configuration (the fixed doubling timer is protocol-inherent) | 1 % loss: 2.5 times one-way, 2.5 times request/response (probe, 20 ms) | S4, S7, F-044, W-2 |
| 3 | B-3 | Bulk with 1 KiB blocks is packet-rate bound: 0.41 of framed TCP | configuration | 2.4 times where the MTU allows 4 KiB blocks (0.98 of TCP, S3) | S3, S2 |
| 4 | B-4 | The responder's confirmation schedule: ordered-container work per confirmation entry, repeated about five times | implementation + configuration (`delivered_repeats`); the blind repeat is protocol-inherent | one-way: 1.6 times (probe `delivered_repeats` 1); 4 KiB request/response at 1024 open: 1.1 | S3, S6 ceiling, F-041, F-046 |
| 5 | B-5 | Reassembly bound reached: blocks of new messages are dropped, the sender resends | protocol-inherent (no flow control, W-7) + configuration (the bound) | when it happens, about 12 times the goodput (103 against 1250 messages/s); it is intermittent | S3, F-033 |
| 6 | B-6 | Sender memory 14.5 GiB at 4 MiB messages | configuration (the closed loop's window) + protocol-inherent (queue bounded by count, no back pressure) | 99.8 % of the resident size at the same rate (probe, window 4); rate none | S1, S3, F-027 |
| 7 | B-7 | One-way overload: goodput 0.48 to 0.60 of the offered-100 % rate, 18 % of the bytes resent | harness (generator spin) + implementation, cause not separated | up to 2 times (the rate of the 100 % row); not separable | S5, F-037 |
| 8 | B-8 | Allocations on the data path (8 to 21 a message, 1.4 a block) | implementation | at most 15 % of the library's user time | S3 |
| 9 | B-9 | The library's histograms (`latency_histograms`, `recovery_histograms`) | configuration | one-way 1.08 times (about the noise bound); none at 4 KiB request/response | S3 |

Not bottlenecks, with their evidence: B-10 the S7 reading of `request_recovery_ms` (explained, a definition); B-11 the S6 fall of the library's rate with more CPUs (not reproduced).

## B-1. The 1 ms sleep of the send thread (implementation)

`sender_send_messages` (`src/mdp/sender.cc`): when a pass builds an empty batch, the thread sleeps 1 ms; it is the only sleep of the library's threads. A request/response round trip meets it twice (the requester's send thread after the application's
`send`, the responder's after its answer).
**Evidence.** `reqresp_open1` (one request open): round trip p50 1.18 ms, rate 782 requests/s, every library thread 0.03 busy, `clock_nanosleep` 1.8 calls a message in the strace pass of both processes. `reqresp_open64` (the primary workload's plateau): 33.1 thousand requests/s,
round trip p50 1.57 ms, every thread 0.13 to 0.21 busy (the rate is open requests over the round trip: Little's law, 64 over 1.57 ms is 41 thousand, the batches take the rest); `reqresp_cores1` and `reqresp_cores4` the same (all threads under 0.21).
**Probe (a scratch copy, not the tree).** `git archive HEAD` into a scratch directory, `sleep_for(1ms)` replaced by `sleep_for(20us)` at `sender.cc:434`, `meson setup build --buildtype=release -Dcpp_args=-g`, `ninja src/peer/mdp_peer`, then each job with `--peer <that mdp_peer>`
(`reqresp_open1.sleep20us.r1..r3` and the others of that name, 3 takes each):

| job | requests/s, default (median) | requests/s, 20 microseconds (median of 3) | round trip p50 | CPU ns per message (requester) |
| --- | --- | --- | --- | --- |
| `reqresp_open1` | 782 (3 takes) | 6540 | 1.18 ms to 0.16 ms | 76 600 to 49 100 (the threads wake 11 thousand times a second) |
| `reqresp_open64` | 33 852 (3 takes) | 81 795 | 1.57 ms to 0.66 ms | 11 540 to 9 270 |
| `reqresp_open1024` | 109 311 (3 takes) | 98 735 | 8.4 ms to 9.4 ms | not read |
| `oneway_cores4` (data datagrams/s) | 251 256 | 240 360 | | |

**Recoverable.** At 64 open 2.4 times, bounded by what the next limit is (S3: framed TCP 144 thousand requests/s at 64 open); at 1 open 8.4 times; none where the batches already hide the sleep (1024 open: the busy wake-ups cost 9 %) and none one-way. The price is idle CPU at low load (one open:
the library threads 0.03 to 0.2 busy). 20 microseconds is a probe value, not a proposal. **Command:** `python3 tools/profile/profile.py run reqresp_open64` (and `reqresp_open1`); the probe: the recipe above, then `python3 tools/profile/profile.py run reqresp_open64 --peer <scratch mdp_peer> --out runs/profiles/reqresp_open64.sleep20us.r1`.

## B-2. The retransmission timer under loss (configuration)

One-way 1 KiB at 1 % loss (`loss_oneway_1pct`) delivers 104 thousand messages/s against 259 thousand at 0 % (`loss_oneway_0`) while only 1.3 % of the bytes are resent (`retransmitted_bytes_share`): the cost is the wait of the lost datagrams, not the
bandwidth of the resends; the same in request/response (`loss_reqresp_1pct`: 11.8 thousand requests/s, 1.9 % of bytes resent; clean 33 to 34 thousand, `reqresp_open64`). **Probe** (`packet_retransmission_timeout=20ms` by `--config`, the sweep's other keys as they were): `loss_oneway_1pct_timeout20ms` 260 thousand messages/s
(data datagrams 290 thousand against 104 thousand a second, median of 3 takes, ranges 282-299 and 100-130), the same as 0 % (259 thousand); `loss_reqresp_1pct_timeout20ms` 29.3 thousand requests/s against 11.8 (medians of 3 takes). The price: the resent bytes rise to 9.4 % one-way
(the median confirmation takes 11.5 ms there against 9.4 ms at 0 %: with a 20 ms timer a late confirmation brings an early resend). At 0 % the one-way sender resends 1.4 % of its bytes already (`loss_oneway_0`: 54 thousand data retransmissions, the receiver refused 14 thousand datagrams at its own queue: `rx_queue_full`).
**Recoverable:** 2.5 times at 1 % loss for both workloads, by the key's value; a timer that follows the measured round trip is the protocol side (the timer is fixed and doubles, W-2). **Command:** `python3 tools/profile/profile.py run loss_oneway_1pct` and `loss_oneway_1pct_timeout20ms`
(likewise `loss_reqresp_1pct`, `loss_reqresp_1pct_timeout20ms`). Recovery after a burst or an outage is the same timer (F-044).

## B-3. Bulk with 1 KiB blocks (configuration)

`bulk_1mib_1k`: 545 messages/s of 1 MiB (0.56 million datagrams a second, S3: 0.41 of framed TCP). The requester's `mdp-send` is 0.64 busy and **0.53 of it is system time** (`sendmmsg`, 32 datagrams a call), its user time 0.10; the responder's `mdp-recv` 0.62 busy, 0.46 system, 71 thousand wake-ups a second (about 8
datagrams a wake-up); the generator 0.87. The sender thread's user-space work is about 0.18 microseconds per datagram (0.10 busy over 0.56 million a second) and the rest is the kernel's per-datagram path, which a user-space profile does not show (the owner's command in s8-results.md). The same message in 4 KiB blocks (`bulk_1mib_4k_bound7`) is 0.32 million datagrams a second
at 1.25 thousand messages/s, and with 8 KiB (`bulk_1mib_8k`) 0.16 million at 1.26 thousand: **the generator is the busiest thread there (1.00 busy, `peer::payload::crc32` first), the library's threads are at 0.34 to 0.49**: the 0.98 of TCP of S3 is the harness's bound, not the library's.
**Recoverable:** 2.4 times by the block size where the path MTU allows 4 KiB (S3 `blocksize_bulk`: 0.41 to 0.98 of TCP); what the library can still win at 1 KiB is not separable from the kernel's share here. **Command:** `python3 tools/profile/profile.py run bulk_1mib_1k` (contrasts `bulk_1mib_4k_bound7`, `bulk_1mib_8k`).

## B-4. The confirmation schedule (implementation, configuration)

F-046 carries the evidence and the witness (`tools/witnesses/F-046`). One-way 1 KiB, 4 CPUs (`oneway_cores4`): no thread above 0.51 busy; the responder's `mdp-send` has 96.5 % of its samples in `receiver_window::poll`, the leaves are `std::set` and `std::map` operations; it spends 1.93 microseconds of CPU per message
(16 senders, `oneway_senders16`: 3.14) and sends 4.8 confirmation entries again per message (16 senders: 7.6). The window is not the limit: `oneway_cores4_window1k` 276 thousand datagrams/s, default (4096) 251, `oneway_cores4_window16k` 192 (3 takes each). Probe `delivered_repeats=1`: 408 thousand (1.62 times), the send thread 0.79 microseconds per message; at 1024 open 4 KiB request/response 245 against 221 thousand (1.11 times).
**Recoverable:** one-way up to 1.6 times from the repeat count alone; what the container work itself is worth (a structure with fewer operations per entry) is not measured; with 16 senders the three takes of each variant scatter by 25 % and no difference is told from noise. **Not known:** what bounds the rate after it (the requester's send thread is the busiest then, 0.56), and whether the two threads of the
responder wait for each other on the peer's mutex (`perf lock`, root). **Command:** `python3 tools/profile/profile.py run oneway_cores4` (and `oneway_cores4_delivered1`, `oneway_senders16`, `oneway_cores4_window1k`, `oneway_cores4_window16k`); read the families with `python3 tools/profile/profile.py rates results/profiles/oneway_cores4*`.

## B-5. The reassembly bound (protocol-inherent, configuration)

`reassembly_bound_1mib` (4 KiB blocks, `max_message_size` 1 MiB, so the bound is 4 MiB: four messages): the receiver completes 103 messages/s against 1.25 thousand in `bulk_1mib_4k_bound7`; of the 8.5 million datagrams it received it dropped 7.4 million at the bound (`blocks_dropped_limit`, 87 %), and the sender resent 87 % of its bytes.
Both sides work for nothing: the sender's `mdp-send` 0.72 busy (0.55 of it system) resending, its `mdp-recv` 0.00 (no confirmation comes back) and the generator 0.01 (the window of 4096 open messages is full); the receiver's `mdp-recv` 0.65 busy with 73 thousand wake-ups a second. One mechanism, not two: the bound is full of incomplete messages,
the sender's window is full of unconfirmed ones whose blocks it keeps resending on the doubling timer (200 ms), and nearly every resent block is dropped again at the bound; nothing in the receiver tells the sender to wait (no flow control, W-7). The same configuration is **bistable**: `reassembly_bound` (`max_message_size` 2 MiB, bound 8 MiB, the witness's point) ran at 1.24 thousand messages/s with the peak at 7.3 of 8 MiB, not collapsed, in 1 of 1 takes here
(the witness of F-033 collapses that point in other takes; an earlier take of `reassembly_bound_1mib` of this stage, kept in the scratchpad, gave 54 messages/s). **Recoverable:** the whole of the collapse where it happens (about 12 times); its frequency is not measured here.
**Command:** `python3 tools/profile/profile.py run reassembly_bound_1mib` (and `reassembly_bound`).

## B-6. Sender memory at large messages (configuration, protocol-inherent)

`bulk_4mib_1k`: the requester's resident size grows 0.6 GiB a second to 14.5 GiB and holds, the responder's stays at 20 MiB; the rate is 133 messages/s (0.56 GB/s) throughout. The queue of the library is bounded by a count of messages (`max_enqueued_messages`), not bytes, and nothing makes the generator wait for the network: the harness's closed loop keeps 4096 messages open
(`--outstanding 4096`), so up to 16 GiB of 4 MiB messages can queue and 14.5 GiB (3.5 thousand messages) do. **Probe** `bulk_4mib_1k_window4` (`--outstanding 4`): 32 MiB resident, the same 133.3 messages/s. So the growth is the queue the generator fills, not a leak (the allocator's share is not separated). **Recoverable:** 99.8 % of the memory at the same rate, by the window (configuration); a library that bounds its queue in bytes or blocks the caller is the protocol side (W-7). **Command:** `python3 tools/profile/profile.py run bulk_4mib_1k` (and `bulk_4mib_1k_window4`).

## B-7. One-way overload (harness, implementation; cause not separated)

`oneway_overload` (offered 150 % of the closed-loop rate): 129 thousand messages/s against 268 thousand at 100 % (`oneway_load100`, nothing resent); 18 % of the bytes resent. The generator is 0.82 busy: `__sched_yield` 12 %, mutex lock and unlock 25 % of its samples (a busy retry on a full queue, `src/peer/`), the library's threads 0.14 to 0.29 busy.
**It is not the generator taking the library's CPU:** the same job on 8 CPUs (`oneway_overload.cpus8`, `--cpus`) gives 115 thousand messages/s and 19 % resent. The next candidate is the generator's retries contending for the peer's queue mutex with the library's send thread (0.2 `futex` calls a message): not tested (`perf lock`, root). **Recoverable:** at most the 100 % row's rate (2 times); the part
that is the harness's (an application waits on a full queue differently, F-037) is not separable. **Command:** `python3 tools/profile/profile.py run oneway_overload` (and `oneway_load100`).

## B-8. Allocations on the data path (implementation)

Counting `operator new` (`-Dcount_allocs=true`, a separate run of the same plan): one-way 1 KiB 8.05 allocations a message at the requester, 13.4 at the responder (`oneway_cores4`); 4 KiB request/response 21 and 20 (`reqresp_open64`); 1 MiB messages in 1 KiB blocks 1459 and 2090 a message (1.4 and 2.0 a block, `bulk_1mib_1k`). In `bulk_1mib_1k` the unresolved leaves under `operator_new` and the frees (`std::__new_allocator::deallocate`, `cfree`) are 12 to 15 % of the requester's `mdp-send` self samples and 9 % of the responder's `mdp-recv`. **Recoverable:** at most 15 % of the library's user time (an estimate from the samples' share; no variant was measured). **Command:** `python3 tools/profile/profile.py run oneway_cores4` (allocation section of `summary.txt`).

## B-9. The histograms (configuration)

The sweeps pin `latency_histograms` and `recovery_histograms` on. With both off (`oneway_cores4_nohist`, `reqresp_open1024_nohist`, `oneway_senders16_nohist`; 3 takes each): one-way 272 against 251 thousand data datagrams/s (1.08, at the noise bound of 6 %), 4 KiB request/response at 1024 open 222 against 221 thousand, 16 senders scatter. **Recoverable:** at most 8 % one-way, none at request/response.
**Command:** `python3 tools/profile/profile.py run oneway_cores4_nohist`.

## B-10. Not a bottleneck: `request_recovery_ms` reads 201 ms where the round trip says 106 ms

S7 left it unreconciled. The two numbers measure different spans. The peer's `request_recovery_ms` is the time **from the filter's last dropped datagram to the completion of the latest request that took a timeout or more** (`src/peer/runner.cc`, the block that sets `request_recovery_ms`; `slow_completion_ns_` takes the latest
completion of a request whose round trip is at least the timeout). The 106 ms is **from the end of the outage to the first completion**. The last drop is not the end of the outage: nothing is sent between a request's last scheduled resend inside the outage and the next one, which passes. In the run of the 0.5 s outage (`runs/reqresp_outage/unoptimized.outage=0.5.r1.*`, the requester's
`req.csv`, column `filter_tx_dropped` of the instance rows) the count reaches 131 at the 404 ms sample, 132 at the 505 ms sample and stays; the first responses arrive in the 606 ms sample (the timer: 600). So the last drop is between 404 and 505 ms, about 100 ms before the outage ended at 500 ms, and 606 minus about 405 is the 201 reported; 606 minus 500 is the 106. The same gap, shortened, reads for 2 s (1092 against 1008) and 5 s (1268 against 1207).
Re-take: `python3 tools/bench/run.py reqresp_outage --only value=0.5 --only repeat=1`, then the column. Not pinned by a test (the drop's time is not recorded, only its count in the series): the explanation holds for the series read, not for every run.

## B-11. Not reproduced: the library's rate falls with more CPUs (S6)

`reqresp_cores1` (1 CPU for both processes), `reqresp_cores4` (4): 57.2 and 66.3 thousand data datagrams a second (3 takes each, medians; ranges 57.2-57.3 and 65.4-67.4), so 4 CPUs are 16 % above 1 here, not below. S6's cores rows are S1's runs under profile=performance, and the two states are not set side by side; here every library thread is at most 0.21 busy at both settings, the loop is B-1's.
**Command:** `python3 tools/profile/profile.py run reqresp_cores1` and `reqresp_cores4`.
