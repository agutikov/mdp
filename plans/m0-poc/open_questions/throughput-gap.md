# Throughput gap to the original: measured and explained (P1a-A2, F-013)

Question (F-013): the owner saw the current build about 40 times below
`mdp-original` in packets/s. How much is it under controlled conditions, where
does it go, and what can parity fixes recover? **Answer in short:** the 40 times
was mostly the build type (debug: 22.7 times on this host); at `buildtype=release`
the gap is **2.8 times** (0.905 M data datagrams/s against 0.327 M confirmed,
delivered and verified 1 KiB messages/s). Parity fixes recover nothing
measurable (one made). The remaining gap is per-message reliability bookkeeping
the original does not do, held under one per-peer mutex, plus a loss mechanism
(closed loop larger than the socket buffer, 200 ms retransmission timeout).
The largest single factor is the delivered-entry repeats (+39 % when off). All of
it is beyond parity: listed for P5 and the owner in
[performance-issues.md](performance-issues.md). Cited by nothing in the product.

## 1. Method

- Script: `tools/compare_original/run.py` (pair of peers, pinning, kernel UDP
  counters, per-CPU busy) and `tools/compare_original/profile.py` (perf, both
  builds, per thread). Builds: `tools/bench_build.sh` (current tree) and
  `BUILDTYPE=release tools/build_original.sh` (the tag), both `buildtype=release`
  (`-O3`); the benchmark build type is the variable `BUILDTYPE` of both scripts
  (default release; the gate's `build/` stays debug). Committed output:
  `tools/compare_original/result.txt`.
- Conditions (printed by the script): i9-14900HX, Linux 7.3.4, AC power, platform
  profile `performance`, EPP `performance`, governor `powersave` (intel_pstate,
  turbo on), `lo` qdisc `noqueue`, `rmem_max`/`wmem_max` 4 MiB. Pinning on
  P-cores, no SMT siblings shared: original receiver process 2,4, sender 6,8;
  current library threads the same, test-application threads 10 (receiver) and
  12 (sender). 1:1 over loopback, 1 KiB, max rate, 8 s runs, mean of the
  middle seconds, 3 repeats (factor runs: 2).
- **What is compared** (Q-003): the original's receiver data datagrams/s (it
  neither confirms nor delivers, F-002, F-003) against the current receiver's
  **goodput**: messages/s confirmed, delivered and verified, one datagram each.
  The current sender's confirmed rate and wire rate are printed beside it.
- **Battery runs do not count.** The first factor runs were taken on battery with
  the power-saver profile: every number was about 3.6 times lower (0.09 M
  msg/s) and the ranking of factors shifted. All numbers below were re-taken on
  AC.
- Loss is read from the kernel (`/proc/net/snmp` `Udp: RcvbufErrors`), CPU from
  `/proc/stat` per pinned CPU (on loopback the receive softirq runs on the
  sending CPU, so per-thread accounting misses it).

## 2. Comparison

| Build type | Original: sender tx, receiver data (Mpkt/s) | Current: receiver goodput (M msg/s) | Ratio |
| --- | --- | --- | --- |
| release, 3 runs | 0.906, **0.905** (drops 0) | **0.328** (0.320, 0.327, 0.337) | **2.76** |
| debug, 2 runs | 0.927, 0.930 | 0.041 | 22.7 |

The original runs as fast in debug as in release: its time is in the kernel
(its receiver thread: 0.22 s user, 1.92 s system in 3.1 s). The current build
loses a factor 8 to the debug build. The original's 7 % "loss" of the reference
note was an artifact of including a partial interval; the kernel counts no drop
(corrected in `../findings/reference-original-numbers.md`).

CPU per message, all pinned CPUs together (kernel time included):

| Build | Library threads (µs per message) | Test application threads | Total |
| --- | --- | --- | --- |
| original (per data datagram) | 2.3 (generator inside the library) | - | 2.3 |
| current, release defaults | 5.6 (receiver 3.1, sender 2.6) | 2.8 (verify 1.5, generate 1.3) | 8.4 |
| current, `delivered_repeats=0` | 4.0 | 2.3 | 6.3 |

No CPU is saturated in any current run (busiest 60 %): throughput is set by the
closed loop and its losses (section 4), not by a CPU running out.

## 3. Decomposition, one factor at a time

Release, AC, 2 runs each; baseline 0.327 M msg/s (5 runs, spread ±3 %).
Changed code variants were built from the tree with one change each (patches in
the stage's working notes, none kept except R-4).

| Factor | Change | Goodput (M msg/s) | Recovered | Socket drops per run | Notes |
| --- | --- | --- | --- | --- | --- |
| build type | debug instead of release | 0.041 | -87 % | 0 | the owner's 40 times |
| checksum (A5) | `crc32c` instead of off (default) | 0.313 | -4 % | 34 k | default stays off |
| logging | `--log-level off` | 0.322 | 0 | 33 k | spdlog is not in the hot path |
| stats counters | all counter updates removed | 0.342 | +5 % | 29 k | P5 (S-5) |
| per-message copy | `receive()` moves instead of copying | 0.321 | 0 | 31 k | kept as parity fix (R-4) |
| locking / wake-ups | one notify per batch instead of per message | 0.325 | 0 | 30 k | P5 (R-5) |
| round budget | 256 instead of 32 data datagrams per round | 0.321 | 0 | 31 k | not wrongly sized at one peer |
| 1 ms idle sleep (F-008) | yield instead of sleep | 0.176 | **-46 %** | 35 k | spinning starves the receiver thread; a wake-up is the P5 form (S-6) |
| all parity candidates | counters off + move + batched notify | 0.329 | +1 % | 30 k | |
| delivered repeats | `delivered_repeats=0` (default 5) | **0.455** | **+39 %** | 6-9 k | receiver RSS 43 MiB instead of 310-390 MiB (R-2) |
| both | parity candidates + `delivered_repeats=0` | 0.484 | +48 % | 2-7 k | |
| window | `--outstanding 1024` (default 4096) | 0.343 | +5 % | **0** | confirmation p50 2.6 ms, p99 6 ms |
| window | `--outstanding 16384` | 0.140 | -57 % | 220 k | 16 % retransmitted |
| window + repeats | 1024 and `delivered_repeats=0` | 0.429 | +31 % | 0 | |
| test application | `--no-verify` on both sides | 0.306 | -6 % | 37 k | lighter application, burstier traffic, more drops |
| timers | retransmissions at 0 % netem | - | - | - | none spurious: retransmitted datagrams (1.2 %) match the kernel's drops; with no drops (`--outstanding 1024`) none are retransmitted |

Earlier battery runs (not comparable in absolute terms) also gave:
`heartbeat_interval` 10 ms -20 %, retransmission timeout 20 ms worse than 200 ms.

## 4. Where the time goes

Profiles (AC, release with symbols, 3 s, user stacks only; shares of the
thread's user samples; thread busy from `/proc`): `profile.py --which both`,
renderings in `build/compare_original/profile-*` (not committed).

| Thread | Busy (user + system) | Inclusive user share |
| --- | --- | --- |
| original receiver: receiver | 69 % (90 % of it system: `recvmmsg` copies) | peer lookup by address 26 %, `pthread_mutex_lock` 16 % |
| original receiver: sender (confirmations) | 41 % | confirmation scan 74 %, of it `clock_gettime` per entry 60 % |
| original sender: sender | 58 % (98 % system: `sendmmsg` and the loopback delivery) | generating load 74 % |
| current receiver: `mdp-recv` | 39 % | `handle_data_msg` 71 %: `receiver_window::set_due` 36 %, `deliver` 11 %, `classify` 8 %; `pthread_mutex_lock` 11 %; counters 6 % |
| current receiver: `mdp-send` | 50 % | `receiver_window::poll` **94 %** (confirmation and delivered-entry repeats, set erase and insert) |
| current receiver: `peer-rx` (test application) | 47 % | payload check 59 % (software CRC 31 %), `receive()` 34 % |
| current sender: `mdp-send` | 37 % (system 81 %) | `collect_tx` 54 %: `sender_window::on_sent` 40 % (map and set node allocation 21 %); counters 13 %; `shared_ptr` reference counting about 13 %; `operator new` 22 % |
| current sender: `mdp-recv` | 26 % | `on_entries` 72 % (lookups, settle: map and set nodes) |
| current sender: `peer-gen` (test application) | 33 % | payload build 65 % (software CRC 38 %), `send()` 25 % |

The mechanism of the gap:

1. **Per-message bookkeeping in node-based containers.** Every message costs
   about 4 heap nodes and 8 tree updates in the sender window and 2 map and 7
   set operations in the receiver window over its life (S-1, R-1); the
   original does none of it.
2. **One mutex per peer.** All of it runs under the peer's mutex, taken by the
   receiver thread per datagram, by the sender thread per confirmation and per
   round, and by the application in `send()` and `receive()` (R-6). From the
   profiles, the receiver's two library threads hold it for about 58 % of the
   run (user time of `handle_data_msg`, which runs under it whole,
   `handle_confirm_msg` and `receiver_window::poll`; 43 % with
   `delivered_repeats=0`), the application's share not counted. While the confirmation thread repeats
   delivered entries under the mutex, the data path waits.
3. **Loss from the closed loop.** The socket gets 16 MiB requested but 8 MiB
   (twice `rmem_max`), which holds 3640 datagrams of 1044 bytes (2304 bytes of
   accounting each, measured with a direct probe), fewer than the 4096 messages
   the test peer keeps outstanding. Bursts overflow the socket (about 1.2 %
   of datagrams, all retransmitted), and each loss holds a window slot for the
   200 ms retransmission timeout (confirmation p99 218 ms). With 1024
   outstanding nothing is lost and the loop runs at outstanding / latency
   (1024 / 2.6-3.0 ms), still with no CPU saturated.
4. **Delivered-entry repeats** multiply items 1-3: about 2 M live entries, 5
   repeats per message on the wire, 4.5 ignored entries per message at the
   sender, 300+ MiB at the receiver (R-2).

Not causes: logging, the checksum at its default, the round budget, wake-up
notifications per message, spurious retransmissions.

## 5. Parity fixes

Only one per-packet cost found qualifies as an accident of P1 rather than a
feature: `receive()` copied every payload a second time although the queue
entry owns it (`src/mdp/messaging.cc:238`, now a move; R-4). It changes no
measured number (the run is not CPU-bound) and saves one allocation and copy
per message on the application thread. Proved by the existing payload checks
(every test that receives compares the bytes; `tests/test_large_invariance.cc`
across sizes and block counts). The other candidates are P1 features (counters)
or measured as no gain; they are listed for P5. No wrong answer was found:
`../findings/regressions.md` is unchanged.

## 6. Remaining gap and its cause

At release on this host the current build delivers 0.33 M verified messages/s
against the original's 0.9 M unconfirmed datagrams/s. **The 2.8 times is
reliability bookkeeping (confirmations, delivered confirmations, windows,
event hand-over) done with node-based containers under one per-peer mutex, and
the loss it provokes against the socket buffer; protocol-inherent in what it
does, not in how it does it.** The original pays its 2.3 µs per datagram almost
all in the kernel; the current one pays 5.6 µs per message in its library, of
which the profiles put most in the window structures. What would recover it,
beyond parity (each with its evidence in
[performance-issues.md](performance-issues.md)):

- P5: delivered-entry repeats made cheaper, 5 repeats kept (R-2, +39 % measured
  with the existing key; O-032 ruled);
- P5: ring and per-level FIFO windows (S-1, R-1), state split by owner thread
  instead of one peer mutex (R-6), a wake-up instead of the 1 ms sleep (S-6),
  batched counters and hand-over (S-5, R-5), shared-pointer traffic (S-2);
- done in P1a (O-033, Q-012): the library warns when the kernel caps the socket
  buffer and reports the accepted sizes (P-1);
- M2: flow control and an RTT-based timeout (P-1 c, P-2);
- M3: GSO/GRO trains with `[header][block]` iovecs (buffer-layout H4: 8.7 times
  the datagram rate of `sendmmsg`/`recvmmsg` on loopback at 1 KiB).

## 7. F-013 disposition

Explained: the build type (factor 8 of the current build, none of the original)
and, at release, 2.8 times from reliability bookkeeping and the loss mechanism
above. Not a wrong answer, no regression row. One parity fix made (R-4); the rest
is listed for P5 and the owner. Benchmarks from now on build with
`tools/bench_build.sh` (`BUILDTYPE`, default release).
