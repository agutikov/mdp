# P4-S8 results: profiling

State: **orientation only, profile=balanced, governor=powersave** (AC on). The profile jobs read `/sys/firmware/acpi/platform_profile` and `/sys/class/power_supply/ACAD/online` before and after every job (`state.json` of each folder; start, between the counter and the sampling windows, end) and set the job
aside (exit 3, a `SET_ASIDE` file, retaken) if the state is not AC with a performance or balanced profile: **no job was set aside**; every job of this page read `balanced`, AC on, governor `powersave` (on every pinned CPU), at its start, between and at its end. The load average at the starts was 1.0 to 4.6 (the owner's desktop session beside the pinned CPUs;
the share of the pinned CPUs that were busy before a job was 0 to 0.18). Nothing was changed on the host. Every number is orientation only and is not set beside the numbers of the pages taken under another state.
Build: the benchmark build with `-g` (`BENCH_CPP_ARGS="-g" tools/bench_build.sh`: same code as release), library source unchanged since `0224c51`, so S3-S7's binaries and these are the same code. Loopback, MTU 65536, the sweeps' own plans (the jobs call the runner's plan, so each takes the command line of a sweep point), CPUs 2, 4, 6, 8 (the many-sender jobs 0, 2 ... 14).

## What a profile job is

`python3 tools/profile/profile.py run <job>` (`list`, `check`, `render`, `rates` are the other commands; the jobs are `tools/profile/configs.toml`; `tests/profile/` holds the self-test, the flame graph check is in the gate through `tools/generators.list`). One command per configuration; it leaves a folder
(`runs/profiles/<job>/`, git-ignored, or `--out`) with `command.txt` (its own command line and those of the processes, the `perf` command lines), `state.json`, `profile.json`, `summary.txt`, `raw/` (perf data, perf stat, the peers' JSON and CSV, allocation and `strace` files) and `derived/` (folded stacks and flame graphs). `--publish DIR` copies the small files
(everything but `raw/`) to `results/profiles/<job>/`: this is what is committed. The suite stages (S10-S14) call these commands.
What a job does, in order: the sweep's point is started as the runner would (the processes pinned, the peers' own CSV every second); a **counter window** (`perf stat --per-thread` of `cycles`, `instructions`, `branch-misses`, `cache-misses`, `L1-dcache-load-misses`, user space, with `/proc` CPU time and context switches of every thread before and after);
a **sampling window** (`perf record` 997 Hz, `--call-graph dwarf` 8 KiB, user callchains, all threads of both processes, six seconds; folded per thread into `derived/*.folded`, drawn by `tools/profile/flamegraph.py` into stamped `.svg`); then two **separate runs of the same plan** with a wrapper: the counting `operator new` (`-Dcount_allocs=true`, `build/alloc`) and `strace -f -c` (system calls per message: it slows the processes, so the counts are per message).
The processes' resident size is sampled during the whole job. The data datagram rate of the counter and the sampling window are both written, so the cost of sampling reads off.

Folded files read `frame;frame count` (root first); a picture is the same bytes for the same source and `tools/profile/flamegraph.py --check results/profiles` (192 pictures) fails a stale or edited one. `tools/profile/profile.py render <job>` redraws a folder.

## What was taken

The 31 jobs, each once with the full job and published to `results/profiles/<job>/` (`summary.txt` first). The probes (what-ifs by a configuration key or a peer flag, pictures off) and the base jobs they are read against were taken three times (`.r2`, `.r3`: counters and a two-second record, no allocation or `strace` pass; published as `results/profiles/<job>.r2/` without pictures);
the rate is `python3 tools/profile/profile.py rates results/profiles/<job>*`.

| job | what | data datagrams/s (counter window) | busiest library thread (busy) | generator (busy) |
| --- | --- | --- | --- | --- |
| `reqresp_open1` | 4 KiB request/response, 1 open | 1514 | resp `mdp-send` 0.03 | 0.03 |
| `reqresp_open64` | 64 open, the plateau | 64 780 | resp `mdp-send` 0.19 | 0.21 |
| `reqresp_open1024` | 1024 open, the ceiling | 220 712 | req `mdp-send` 0.37 | 0.45 |
| `reqresp_mtu1500_open2048` | 1 KiB blocks, 2048 open | 509 430 | req `mdp-send` 0.54 | 0.29 |
| `reqresp_cores1`, `reqresp_cores4` | 64 open on 1 and 4 CPUs | 57 336, 65 411 | 0.10, 0.19 | 0.11, 0.21 |
| `oneway_cores1`, `oneway_cores4` | one-way 1 KiB, 1 and 4 CPUs | 132 322, 264 370 | resp `mdp-send` 0.19, 0.51 | 0.14, 0.35 |
| `oneway_senders16` | 16 senders, 1 receiver | 274 387 | resp `mdp-send` 0.68 | 0.17 |
| `oneway_load100`, `oneway_overload` | offered 100 % and 150 % | 268 393, 165 186 | resp `mdp-send` 0.42, 0.29 | 0.76, 0.82 |
| `bulk_1mib_1k`, `bulk_1mib_8k`, `bulk_4mib_1k` | bulk, 1 KiB, 8 KiB, 4 MiB messages | 560 150, 161 590, 549 765 | req `mdp-send` 0.64, resp `mdp-recv` 0.34, req `mdp-send` 0.63 | 0.87, 1.00, 1.00 |
| `bulk_1mib_4k_bound7`, `reassembly_bound`, `reassembly_bound_1mib` | 4 KiB blocks, bounds 28, 8, 4 MiB | 321 062, 319 118, 454 579 | req `mdp-send` 0.49, 0.49, 0.72 | 1.00, 1.00, 0.01 |
| `loss_oneway_0`, `loss_oneway_1pct`, `loss_reqresp_1pct` | the loss rows | 241 903, 130 039, 23 155 | resp `mdp-send` 0.49, 0.36; req `mdp-send` 0.14 | 0.32, 0.18, 0.15 |

Probes, the families the page reads (medians of 3 takes, data datagrams/s of the counter window, range in brackets; the first column is the base):

| family | base | other variant | variant |
| --- | --- | --- | --- |
| one-way 4 CPUs | 251 256 [239 433-264 370] | 271 322 [262 481-283 185] | `oneway_cores4_nohist` (histograms off) |
| | | 407 551 [384 953-409 569] | `oneway_cores4_delivered1` (`delivered_repeats` 1) |
| | | 275 623 [274 174-276 428] | `oneway_cores4_window1k` (`--outstanding 1024`; the base 4096) |
| | | 192 084 [163 187-199 997] | `oneway_cores4_window16k` (`--outstanding 16384`) |
| 4 KiB request/response, 1024 open | 220 599 [219 202-220 712] | 222 408 [221 703-222 839] and 245 148 [244 922-245 413] | `_nohist`, `_delivered1` |
| one-way, 16 senders | 287 352 [274 387-353 358] | 344 515 [289 258-350 382] and 312 847 [309 069-386 461] | `_nohist`, `_delivered1`: scatter of 25 %, no difference told |
| loss 1 %, one-way | 103 860 [99 567-130 039] | 290 267 [282 190-299 018] | `loss_oneway_1pct_timeout20ms` (`packet_retransmission_timeout` 20 ms) |
| loss 1 %, request/response | 23 155 [23 081-23 641] | 59 438 [58 613-59 691] | `loss_reqresp_1pct_timeout20ms` |
| the loop's sleep (a scratch build, see B-1) | requests/s 782, 33 852, 109 311 (open 1, 64, 1024) | 6540, 81 795, 98 735 | `reqresp_open1`, `reqresp_open64`, `reqresp_open1024` with `.sleep20us.r1..r3` |
| overload on 8 CPUs | 129 thousand messages/s | 115 thousand | `oneway_overload.cpus8` (`--cpus 0,2,...,14`) |
| memory at 4 MiB messages | 14.5 GiB, 133.3 messages/s | 32 MiB, 133.3 messages/s | `bulk_4mib_1k_window4` (`--outstanding 4`) |

The what-ifs are by a configuration key (`--config`, the sweeps pin their others) or a peer flag: nothing under `src/` changed. The one exception in kind is the sleep probe: a **scratch copy** of the tree in the session scratchpad with one constant changed, built there; its `mdp_peer` is named by `--peer`
(the job's `summary.txt` carries its path in the `build:` line). The tree's `src/` is as `0224c51`.

## What the profiles say, in short (the entries are in [bottlenecks.md](bottlenecks.md))

- The 4 KiB request/response plateau and the 1 open round trip are the send thread's 1 ms sleep (B-1): every thread is at most 0.21 busy at 64 open; with a 20 microsecond sleep (scratch build) 782 to 6540 requests/s at 1 open and 33.9 to 81.8 thousand at 64 open.
- The one-way ceiling at 2 or more CPUs has no saturated thread; the window is not what bounds it (1024, 4096, 16 384 open: 276, 251, 192 thousand), and the responder's send thread is 96.5 % in `receiver_window::poll`; one repeat of the delivered confirmation instead of five gives 1.6 times (B-4, F-046). F-041's flat aggregate is the same thread with 16 peers (3.14 against 1.93 microseconds a message).
- The loss rows pay the timer, not the resends (B-2): 1.3 % of bytes resent costs 60 % of the one-way rate at 1 % loss; a 20 ms timer gives the 0 % rate back.
- Bulk at 1 KiB blocks is the kernel's per-datagram path (84 % of the sender thread is system time); at 4 and 8 KiB the generator is the busiest thread (1.00) and the library is not the limit (B-3).
- F-027 is the harness's closed loop (window 4096 of 4 MiB messages) over a queue bounded by a count: 32 MiB at window 4 for the same rate (B-6). F-033 is one mechanism, a full bound and a full window of resends (B-5). F-037 is not the generator taking CPU (B-7).
- The S7 reading `request_recovery_ms` 201 against 106 is a difference of definition (B-10); the S6 fall of the rate with CPUs is not seen here (B-11).

## Not run, and what the owner can run

Needs root (the host rule: given, not run). The host allows `perf` for a user process only (`kernel.perf_event_paranoid` 2): the samples and counters are **user space**; the kernel's share (the system time that is 0.4 to 0.55 of the busiest threads in bulk, the loopback path, the wake-ups) is visible only as `/proc` system time.

```
sudo sysctl -w kernel.perf_event_paranoid=1            # kernel-side samples and counters; then python3 tools/profile/profile.py run bulk_1mib_1k --force
sudo perf lock record -p PID -- sleep 5 && perf lock report                                            # lock contention (the peer mutex of B-4 and B-7)
sudo bpftrace -e 'tracepoint:syscalls:sys_enter_* /pid == PID/ { @[probe] = count(); }'                # system call counts without strace's slowdown
```

Not taken: lock contention and wait times (root or eBPF), kernel-side flame graphs, cache-miss rates beyond the per-thread counters in `summary.txt` (they are user space: LLC and L1d misses per 1000 instructions), the `strace` counts of an untraced run (the traced run slows the processes), and the allocation counts' own cost (a separate run).
Drive I/O: none was run.

## Deviations and defaults taken (ledger O-115)

The jobs were taken once with the full job and, for the probes' families, three times with a shorter record; the first batch of exploratory takes (before the tool's last code edit) was discarded and everything on this page was taken after it: the tool's last edit was to make a probe's `--config` key replace a key the sweep pins and to let a timed-out allocation or `strace` pass leave
"unavailable" in the folder instead of failing the job (seven jobs of the first final batch had failed for those reasons and were taken again with the fixed tool; no code under `src/` was edited). `reassembly_bound_1mib`, `bulk_4mib_1k_window4`, `loss_oneway_1pct_timeout20ms` and `loss_reqresp_1pct_timeout20ms`, the sleep probe and `oneway_overload.cpus8` are additions to the brief's list, made to separate what the profile could not.
