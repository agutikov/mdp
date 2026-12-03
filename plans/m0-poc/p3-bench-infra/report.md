# P3 report: benchmark infrastructure

Closes phase P3. The harness runs one command per sweep, in a controlled environment where the host allows it, with repeats,
warm-up, baselines, collectors, aggregation and a validation against known answers. No file of `include/` or `src/` is changed in the
closing stage (`git diff --stat cdcad9d HEAD -- src include` is empty: the commits since then touch only `plans/`, `tools/` and `tests/`).

**Every number in this report is orientation only, profile=balanced.** Taken on this laptop (AC on, platform profile `balanced`, governor
`powersave`, Intel i9-14900HX, 32 logical CPUs). The owner's rule is that only AC plus `performance` gives a result; the profile was not
changed (host rules), and the runner marks every run of this host `orientation_only` in its own record. Each pasted figure is the output
of the command above it; a re-take gives other values within the spread shown. State at the time of the runs:

```
$ cat /sys/class/power_supply/ACAD/online /sys/firmware/acpi/platform_profile /sys/devices/system/cpu/cpu2/cpufreq/scaling_governor
1
balanced
powersave
```

## 1. What P3 delivered

| Stage | Result | Exit criterion and its evidence |
| --- | --- | --- |
| S1 baselines | `udp_mmsg` (raw UDP, `sendmmsg`/`recvmmsg`), `tcp_framed` (length-prefixed TCP), `iperf.py` (iperf2), pair driver `baseline.py`; the same payloads, verifier and summary as `mdp_peer`; iperf2 labelled wire rate, never eligible | each baseline verifies payloads and drains, a corrupted byte is caught at the receiver and absent from the control: `meson test -C build bench`; independence from the library: `tools/check_baselines.sh`; [README](README.md#s1-baseline-peers) |
| S2 environment scripts | `tools/env/`: `netns.sh`, `netem.sh`, `offload.sh`, `sysctl.sh`, `cpu.sh`, `loopback.sh`, `lib.sh`, each with `up`/`down`/`show`/`check`/`--dry-run`; `cpu.sh` changes nothing | dry-run goldens and `check` against canned state, no changing command reached: `python3 tests/env/test_env_scripts.py` (gate step). **The owner-run cycle is pending (O-067)**: section 6 |
| S3 sweep definition | 41 sweep files in `tools/bench/sweeps/` (strict TOML parser `sweep.py`, expansion `plan.py`, the matrix of the ideas as `matrix.toml`, generated `COVERAGE.md`); the primary workload (class `reqresp`) first | parser, every file, plans against the built programs' flags and against `tools/env --dry-run`, every row of the matrix covered or out: `python3 tests/bench/test_sweep.py`, `python3 tools/bench/plan.py --all --check`, `python3 tools/bench/coverage.py --check` |
| S4 runner | `tools/bench/run.py`: refuses a run whose environment check fails, records the power state (never changes it), pins with `taskset`, attaches the collectors, drivers `calibrate`/`restart`, kills every child on any error, writes `runs/<sweep>/<run-id>/` with the run record plus a `bench` section | stand-in peer for the orchestration and a tiny real run per program, dirty flag from temporary repositories, SIGKILL/SIGTERM of the runner: `meson test -C build bench_runner`; two invocations agree within the sweep's spread: `run.py --compare`, [README](README.md#s4-runner) |
| S5 aggregation and reports | `tools/bench/report.py`: median, min/max, IQR, spread, repeat count, flagged runs; tables and `.plot.json` + `.svg` stamped with the source hash; class pages never share an axis | statistics by hand, one case per exclusion reason, byte-identical reruns: `python3 tests/bench/test_report.py`; `python3 tools/bench/report.py tests/bench/fixtures/runs --out tests/bench/fixtures/results --orientation --check` (in `tools/generators.list`) |
| S6 validation | known-answer checks in `tools/bench/validate/`: calibration, loss read-back, core placement, warm-up, reproducibility | [harness-validation.md](harness-validation.md); `python3 tests/bench/test_validate.py` (gate step, structure only) and `python3 tools/bench/validate/validate.py all` (by name, reads the clock) |
| S7 close | the coverage summary (section 2), the guide at the top of [tools/bench/README.md](../../../tools/bench/README.md), this report, open items up (section 8) | `python3 tools/bench/coverage.py --check`, `python3 tests/bench/test_sweep.py` (the summary's counts add up, the primary workload comes first); the sweeps in section 4 run from the guide's commands |

Counts that appear in the table: `python3 tools/bench/plan.py --all --summary | wc -l` is the number of sweep files; by class and status,
`python3 tools/bench/plan.py --all --summary | awk '{print $2, $3}' | sort | uniq -c` (26 `reqresp`: 19 ready and 7 needing the owner; 13
`iops`: 9 and 4; 2 `bulk`, ready).

Defaults taken while building P3: O-062 to O-066 (S1), O-067 to O-069 (S2), O-070 to O-074 (S3), O-075 to O-081 (S4), O-082 to O-086 (S5),
O-087 to O-095 (S6 and its follow-up), O-096 to O-098 (S7); all in [the owner ledger](../../owner-ledger.md).

## 2. The matrix: coverage of the ideas' table

Derived, not written by hand: `python3 tools/bench/coverage.py --summary` prints what follows from `sweeps/matrix.toml` (the table of the
ideas, one entry per value) and the sweep files; the same text opens [COVERAGE.md](../../../tools/bench/sweeps/COVERAGE.md), which also
lists every entry with its files and is checked by `coverage.py --check` (gate, generators) and `tests/bench/test_sweep.py`. Status of a
file: `ready` runs on this host without anything only the owner can set up; `needs owner hardware`: namespaces, netem, offloads, sysctl
above the host's limits or other hosts; `out`: not a configuration of the library (MTU 576: a datagram of a 1 KiB block is 1072 bytes and
a datagram larger than the MTU is an error). The primary workload (Q-013) comes first.

### The primary workload first (class `reqresp`)

| File | Status | Varies | Values | Variants | Environment | Needs |
| --- | --- | --- | --- | --- | --- | --- |
| `reqresp_burst_loss` | ready | burst_loss | 4 | unoptimized | loopback | - |
| `reqresp_cores` | ready | cores | 5 | unoptimized, tcp_framed, udp_mmsg | loopback | - |
| `reqresp_duplication` | ready | duplication | 5 | unoptimized | loopback | - |
| `reqresp_incast` | ready | peers | 7 | unoptimized, tcp_framed | loopback | - |
| `reqresp_loss` | ready | loss | 4 | unoptimized | loopback | - |
| `reqresp_mixed_transfer_256mib` | ready | transfer | 2 | unoptimized | loopback | - |
| `reqresp_mixed_transfer_64mib` | ready | transfer | 2 | unoptimized | loopback | - |
| `reqresp_offered_load` | ready | offered_load | 7 | unoptimized, tcp_framed, udp_mmsg | loopback | - |
| `reqresp_outage` | ready | outage | 4 | unoptimized | loopback | - |
| `reqresp_outstanding_mtu1500` | ready | outstanding | 13 | unoptimized, tcp_framed, udp_mmsg | loopback | - |
| `reqresp_outstanding_mtu9000` | ready | outstanding | 13 | unoptimized, tcp_framed, udp_mmsg | loopback | - |
| `reqresp_peer_restart` | ready | peer_restart | 3 | unoptimized | loopback | - |
| `reqresp_read_outstanding` | ready | outstanding | 13 | unoptimized | loopback | - |
| `reqresp_recovery_burst` | ready | burst_drop | 5 | unoptimized | loopback | - |
| `reqresp_reordering` | ready | reorder | 5 | unoptimized | loopback | - |
| `reqresp_size` | ready | size | 6 | unoptimized, tcp_framed, udp_mmsg | loopback | - |
| `reqresp_size_boundary` | ready | size | 2 | unoptimized, tcp_framed | loopback | - |
| `reqresp_topology` | ready | topology | 4 | unoptimized, tcp_framed | loopback | - |
| `reqresp_write_outstanding` | ready | outstanding | 13 | unoptimized | loopback | - |
| `reqresp_heterogeneous` | needs owner hardware | heterogeneous | 4 | unoptimized, tcp_framed | netns | O-067 |
| `reqresp_loss_netns` | needs owner hardware | loss | 4 | unoptimized, tcp_framed | netns | O-067 |
| `reqresp_offload` | needs owner hardware | offload | 2 | unoptimized, tcp_framed, udp_mmsg | netns | O-067 |
| `reqresp_outstanding_netns` | needs owner hardware | outstanding | 13 | unoptimized, tcp_framed, udp_mmsg | netns | O-067 |
| `reqresp_outstanding_physical` | needs owner hardware | outstanding | 13 | unoptimized, tcp_framed, udp_mmsg | physical | O-005 |
| `reqresp_rtt` | needs owner hardware | rtt | 7 | unoptimized, tcp_framed | netns | O-067 |
| `reqresp_sockbuf` | needs owner hardware | sockbuf | 4 | unoptimized, udp_mmsg | loopback | O-067 |

### Each row of the ideas' table

| Row | Entries | Ready | Needs owner hardware | Out | The entries that are not ready |
| --- | --- | --- | --- | --- | --- |
| Protocol | 4 | 4 | 0 | 0 | - |
| TCP buffer | 1 | 1 | 0 | 0 | - |
| Message size | 10 | 10 | 0 | 0 | - |
| Network MTU | 4 | 1 | 2 | 1 | 576 (out); 1500 (O-067); 9000 (O-067) |
| Packet loss | 12 | 12 | 0 | 0 | - |
| RTT | 7 | 0 | 7 | 0 | Native (O-067); 0.1 (O-067); 0.5 (O-067); 1 (O-067); 5 (O-067); 10 (O-067); 50 ms (O-067) |
| Peer count | 7 | 7 | 0 | 0 | - |
| CPU cores | 5 | 5 | 0 | 0 | - |
| Socket buffers | 4 | 0 | 4 | 0 | 128 KiB (O-067); 1 MiB (O-067); 4 MiB (O-067); 16 MiB (O-067) |
| Topology | 4 | 4 | 0 | 0 | - |
| Traffic pattern | 3 | 3 | 0 | 0 | - |
| Offered load | 7 | 7 | 0 | 0 | - |
| Offloading | 2 | 0 | 2 | 0 | enabled (O-067); disabled (O-067) |
| Environment | 3 | 1 | 2 | 0 | veth/network namespaces (O-067); physical network (O-005) |
| Additional scenarios | 6 | 5 | 1 | 0 | heterogeneous network conditions (O-067) |

### What the owner provides

A run that needs it is refused by the runner (`needs owner environment`) until `tools/env` reads back the state; the
agent never sets it up. Every run on a host that is not on mains power in the `performance` profile is `orientation
only` whatever the sweep is: that profile is the owner's too.

| Needs (owner-ledger ids) | Files | Why | Entries covered by no `ready` file |
| --- | --- | --- | --- |
| O-005 | `reqresp_outstanding_physical` | needs two hosts and a physical link that the owner provides | 1 |
| O-067 | `loss_wide_netns`, `mtu_netns`, `offload_iops`, `reqresp_heterogeneous`, `reqresp_loss_netns`, `reqresp_offload`, `reqresp_outstanding_netns`, `reqresp_rtt`, `reqresp_sockbuf`, `sockbuf_iops` | buffers above net.core.rmem_max need tools/env/sysctl.sh up (root); needs the namespaces and netem of tools/env, which the owner runs (root) | 17 |

Reading. **Ready** does not mean "every row runs to completion": section 5 lists what the runner refuses or what ends ineligible even
in a ready file. **Q-013 on this host**: the 4 KiB request/response sweeps of the library and of the three baselines (`reqresp_outstanding_mtu9000`
and `_mtu1500`, `reqresp_read_outstanding`, `reqresp_write_outstanding`, size, loss by the library's filter, duplication, reordering, burst,
recovery, outage, restart, incast, topology, offered load, cores, the 64 and 256 MiB transfer, 4096 against 4160) are ready; what needs
the owner's environment is everything on a real path: MTU 1500 and 9000 as veth MTUs, the round trip, offloads, socket buffers above
`net.core.rmem_max`, loss by netem (and so TCP under loss), heterogeneous paths (O-067), and the physical link (O-005). Every number
that is a result needs the `performance` profile on AC (O-060): the profile is the owner's.

## 3. The harness validation: verdict

Full text with the commands and their output: [harness-validation.md](harness-validation.md). All numbers there are orientation only,
profile=balanced.

| Check | Verdict |
| --- | --- |
| Calibration (a responder of known cost, `tcp_framed --work-ns`) | pass: the configured cost per request is recovered within 5.8 % (CPU) and 2.9 % (rate) of the stub's own count; CPU of a process equals `/proc` read independently to the tick |
| Loss read-back without root | pass: the library's filter 18 of 18 peer counts and the shim 10 of 10 directions within 5 standard deviations of 1, 5, 20 %; the shim's counts equal the replay of its seed; the report's kept throughput equals the hand computation. One shim run in eight did not finish (F-020) |
| Loss read-back with netem | not run: written, dry run held by the gate, owner-run (O-067, O-089) |
| Core placement | pass: `Cpus_allowed_list` and the CPUs the threads ran on, read from `/proc`, are the budget; budgets that cannot be placed are refused |
| Warm-up removal | pass: a steady stub gives the same number with and without it (8832 and 8827 req/s); a ramp is seen without it (6406 against a known 6422 req/s) |
| Reproducibility | the last take agrees at 8 of 8 points; one point (the library, one-way 1 KiB) differed 16.9 % in an earlier take and its nine repeats range 21 % (F-022, the system's noise, O-093) |

Verdict: the harness recovers what it is given where it can be given (a cost, a loss, a placement, a ramp) and reproduces the noise of
what it measures; it is not yet validated against a real network (netem), against the `performance` profile or against a physical
path. P4 is not blocked (O-093); the by-name checks are to be taken again on the `performance` profile before P4-S1 takes a noise floor
from them (O-091, section 6). After F-021's fix the `unoptimized` iops rows enter the medians (F-021 file), which the validation text
describes as they were when taken.

## 4. Real short example sweeps (loopback)

Orientation only, profile=balanced: three of the committed sweeps, `--quick` (3 s of load, 1 s warm-up, 3 repeats, recorded in every run
as `quick_override`), on the clean tree of commit `12b0183`. Not results and not committed. Re-take (the numbers differ within the spread):

```
$ tools/bench/run.py reqresp_outstanding_mtu9000 --quick --only value=1,16,256 --runs-dir /tmp/ex/runs       # 27 runs
$ tools/bench/run.py reqresp_loss --quick --runs-dir /tmp/ex/runs                                            # 12 runs
$ tools/bench/run.py msgsize_iops --quick --only variant=unoptimized,tcp_framed,udp_mmsg --only value=64B,1KiB --runs-dir /tmp/ex/runs   # 18 runs
$ tools/bench/report.py /tmp/ex/runs --out /tmp/ex/res                   # every run left out: power_state, quick_override
$ tools/bench/report.py /tmp/ex/runs --out /tmp/ex/res --orientation     # the three pages below
msgsize_iops                       class iops     6 points; runs: 18 used, 0 excluded, 0 not run, 0 damaged; ORIENTATION ONLY
reqresp_loss                       class reqresp  4 points; runs: 12 used, 0 excluded, 0 not run, 0 damaged; ORIENTATION ONLY
reqresp_outstanding_mtu9000        class reqresp  9 points; runs: 27 used, 0 excluded, 0 not run, 0 damaged; ORIENTATION ONLY
```

(Every run printed `ORIENTATION ONLY; NOT ELIGIBLE; flags: power_state, quick_override`; each page starts with the environment
fingerprint.) The points tables of the pages (`<sweep>.md`; the primary metric is requests or messages per second):

**`reqresp_outstanding_mtu9000`** (Q-013: 4 KiB requests, MTU 9000 as the loopback's block size, 4 CPUs shared by both processes)

| value | variant | status | runs used / read | median | min .. max | IQR (q1 .. q3) | spread | rtt p50 us | rtt p99 us | rtt p99.9 us | cpu ns per request | commit |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | tcp_framed | orientation only | 3 / 3 | 41905 | 40755 .. 41928 | 41330 .. 41916 | 2.8% | 20.48 | 30.72 | 106.5 | 21606 | 12b018310bdf |
| 16 | tcp_framed | orientation only | 3 / 3 | 86279 | 79408 .. 90042 | 82843 .. 88160 | 12.3% | 114.7 | 213.0 | 294.9 | 16172 | 12b018310bdf |
| 256 | tcp_framed | orientation only | 3 / 3 | 101384 | 100988 .. 101622 | 101186 .. 101503 | 0.6% | 1573 | 1835 | 2884 | 15517 | 12b018310bdf |
| 1 | udp_mmsg | orientation only | 3 / 3 | 43197 | 43033 .. 43647 | 43115 .. 43422 | 1.4% | 20.48 | 32.77 | 81.92 | 21643 | 12b018310bdf |
| 16 | udp_mmsg | orientation only | 3 / 3 | 126741 | 117305 .. 127147 | 122023 .. 126944 | 7.8% | 106.5 | 131.1 | 163.8 | 14825 | 12b018310bdf |
| 256 | udp_mmsg | orientation only | 3 / 3 | 131588 | 131572 .. 131668 | 131580 .. 131628 | 0.1% | 1049 | 1966 | 1966 | 14293 | 12b018310bdf |
| 1 | unoptimized | orientation only | 3 / 3 | 719.1 | 707.2 .. 723.4 | 713.2 .. 721.3 | 2.2% | 1180 | 2359 | 2359 | 288612 | 12b018310bdf |
| 16 | unoptimized | orientation only | 3 / 3 | 10302 | 9348 .. 10601 | 9825 .. 10451 | 12.2% | 1311 | 2621 | 2621 | 70480 | 12b018310bdf |
| 256 | unoptimized | orientation only | 3 / 3 | 83652 | 83442 .. 84137 | 83547 .. 83895 | 0.8% | 2884 | 4719 | 5663 | 26850 | 12b018310bdf |

**`reqresp_loss`** (the library only; datagrams lost by the library's own seeded filter at each end; round trips in the tail include the 20 ms timeout)

| value | variant | status | runs used / read | median | min .. max | IQR (q1 .. q3) | spread | rtt p50 us | rtt p99 us | rtt p99.9 us | cpu ns per request | commit |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 0 | unoptimized | orientation only | 3 / 3 | 32944 | 31750 .. 33208 | 32347 .. 33076 | 4.4% | 2359 | 2884 | 3932 | 39255 | 12b018310bdf |
| 0.1 | unoptimized | orientation only | 3 / 3 | 27754 | 27206 .. 28651 | 27480 .. 28202 | 5.2% | 1573 | 3146 | 204049 | 46725 | 12b018310bdf |
| 1 | unoptimized | orientation only | 3 / 3 | 11146 | 10968 .. 11826 | 11057 .. 11486 | 7.7% | 1311 | 218104 | 218104 | 73576 | 12b018310bdf |
| 5 | unoptimized | orientation only | 3 / 3 | 2701 | 2646 .. 2746 | 2674 .. 2724 | 3.7% | 1180 | 218104 | 603980 | 132515 | 12b018310bdf |

**`msgsize_iops`** (one-way messages; baselines have no round trip; the library at 1 KiB shows the noise of F-022: 15.2 % over three repeats)

| value | variant | status | runs used / read | median | min .. max | IQR (q1 .. q3) | spread | rtt p50 us | rtt p99 us | rtt p99.9 us | cpu ns per message | commit |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 64B | tcp_framed | orientation only | 3 / 3 | 435009 | 434560 .. 440800 | 434784 .. 437904 | 1.4% | - | - | - | 3135 | 12b018310bdf |
| 1KiB | tcp_framed | orientation only | 3 / 3 | 332691 | 331967 .. 332839 | 332329 .. 332765 | 0.3% | - | - | - | 4525 | 12b018310bdf |
| 64B | udp_mmsg | orientation only | 3 / 3 | 694544 | 686078 .. 700138 | 690311 .. 697341 | 2.0% | - | - | - | 1879 | 12b018310bdf |
| 1KiB | udp_mmsg | orientation only | 3 / 3 | 493419 | 492742 .. 493477 | 493080 .. 493448 | 0.1% | - | - | - | 2940 | 12b018310bdf |
| 64B | unoptimized | orientation only | 3 / 3 | 365403 | 365130 .. 367582 | 365266 .. 366492 | 0.7% | - | - | - | 6279 | 12b018310bdf |
| 1KiB | unoptimized | orientation only | 3 / 3 | 299068 | 264142 .. 309647 | 281605 .. 304357 | 15.2% | - | - | - | 8492 | 12b018310bdf |

Readings, none of them a result: the library at one request open serves 707 to 723 requests/s with a round trip of about a millisecond (consistent with the sender's
1 ms idle sleep, F-008; not shown by this run) where the baselines answer in tens of microseconds, and the gap closes with more requests open (719, 10302, 83652 requests/s at 1, 16, 256
against `tcp_framed` 41905, 86279, 101384); loss costs the library rate and tail as the retransmission timeout says (32944, 27754, 11146,
2701 requests/s at 0, 0.1, 1, 5 %; p99 of 218104 us at 1 %). These shapes are what the harness is for in P4.

## 5. What the harness cannot do yet

Refused by the runner (reason printed, `status.json`; nothing is started; `tools/bench/run.py SWEEP --dry-run` lists the check that fails):

* **A network environment**: every file with `environment.kind = "netns"` (and `reqresp_sockbuf`, `sockbuf_iops`, which need
  `tools/env/sysctl.sh up`) is refused with `needs owner environment (O-067)`: the runner only reads state and never runs `up` or `down`.
  Shown in the S4 evidence of the [README](README.md#s4-runner) (`reqresp_outstanding_netns`).
* **The physical row** (`reqresp_outstanding_physical`): the hosts are the owner's (O-005); the runner starts no process on another host.
* **`heterogeneous`**: one path per peer; `tools/env` builds one pair. Refused.
* **A run off the performance profile**: runs, labelled `orientation_only`; with `--require-performance` it is refused.

Not run, or ends ineligible, in a file the table calls ready:

* **Raw UDP through the loss shim** (`loss_wide_shim`, variants `udp_mmsg` and `udp_raw`): the unpaced sender overruns the Python shim and
  the run fails by timeout (F-020, witness `tools/witnesses/F-020/run.sh`; owner's choice, O-090). The library's rows of the same file run.
* **`reqresp_peer_restart`**: the restarted responder fails `unique_delivery` and `loss_accounting` by construction, so the run is
  ineligible and the report leaves it out of a median unless the owner rules otherwise (O-079).
* **Drivers**: `calibrate` and `restart` run; `outage` on a network is written and was never run (root, O-067).
* **Variants**: `optimized` cannot be listed before the tag `mdp-optimized` exists (P5, O-071); `original` has no run record, packets per
  second only (O-080); iperf2 rows are wire rate and never eligible (O-064).
* **Not built**: a peer flag for a delay (O-069: the library's filter has one, `mdp_peer` does not expose it; no RTT without netem); an option that holds one chosen message back (O-074).
* **Kernel-inclusive hardware counters** need `kernel.perf_event_paranoid` lowered by the owner (O-046); the collectors print the command, never run it.
* **No result exists yet**: every number the harness has produced is orientation only (O-060).

## 6. What the owner must run, and what is re-taken after

Nothing below was run by the agent (host rules): the commands need root or change the host. Review first, nothing changes:

```
tools/env/netns.sh --dry-run up
tools/env/netem.sh --dry-run --rtt 10ms --loss 1 --duplicate 0.5 --reorder 5:50 --rate 100mbit up
tools/env/netem.sh --dry-run --burst-loss 5:4 up
tools/env/offload.sh --dry-run --all off up
tools/env/sysctl.sh --dry-run --buffers 33554432 up
tools/env/cpu.sh --dry-run --sender-cpu 2 --receiver-cpu 4 up
```

**(1) The environment cycle** (O-067; from [tools/env/README.md](../../../tools/env/README.md), "The owner's cycle"; the log is `/tmp/env-cycle.log`;
paste it into [s2-environment-scripts.md](s2-environment-scripts.md)). In the repository root:

```
{
tools/env/loopback.sh check; echo "exit $?"          # expected 1 while the profile is not performance
tools/env/netns.sh check; echo "exit $?"             # expected 1: the namespaces are absent
sudo tools/env/netns.sh --mtu 1500 up
sudo tools/env/netns.sh --mtu 1500 show
sudo tools/env/netns.sh --mtu 1500 check; echo "exit $?"          # expected 0
sudo tools/env/offload.sh --all off up
sudo tools/env/offload.sh --all off check; echo "exit $?"         # expected 0 (a [fixed] feature fails, and is named)
sudo tools/env/netem.sh --rtt 10ms --loss 1 --duplicate 0.5 --reorder 5:50 --rate 100mbit up
sudo tools/env/netem.sh --rtt 10ms --loss 1 --duplicate 0.5 --reorder 5:50 --rate 100mbit check; echo "exit $?"   # expected 0
sudo tools/env/netem.sh --rtt 10ms --loss 2 --duplicate 0.5 --reorder 5:50 --rate 100mbit check; echo "exit $?"   # expected 1
sudo ip netns exec mdp-a tc -s qdisc show dev mdp-a0
sudo ip netns exec mdp-a ping -c 3 -i 0.2 10.78.0.2
sudo tools/env/netem.sh --burst-loss 5:4 up
sudo tools/env/netem.sh --burst-loss 5:4 check; echo "exit $?"    # expected 0
sudo ip netns exec mdp-a tc qdisc show dev mdp-a0
sudo tools/env/netem.sh down
sudo tools/env/netem.sh check; echo "exit $?"                      # expected 0
sudo tools/env/sysctl.sh --buffers 33554432 up
sudo tools/env/sysctl.sh --buffers 33554432 check; echo "exit $?" # expected 0
sudo tools/env/sysctl.sh down
sudo tools/env/offload.sh down
sudo tools/env/netns.sh down
tools/env/netns.sh check; echo "exit $?"                           # expected 1: absent again
sudo tools/env/mtu_netns.sh run; echo "exit $?"                    # expected 0, every line ok (O-061)
} 2>&1 | tee /tmp/env-cycle.log
```

**(2) The netem read-back** (O-089), with the namespaces up and clean of netem; paste the output over the validation report's section 2:

```
sudo tools/env/netns.sh --mtu 1500 up
sudo python3 tools/bench/validate/netem_readback.py          # 1, 5 and 20 % read back within the binomial bound
sudo tools/env/netns.sh down
```

**(3) The MTU guard on a real veth pair** (O-061; it is the last line of the cycle above, and runs alone with):

```
sudo tools/env/mtu_netns.sh run
```

**(4) The performance profile** (O-060; the agent never changes it). On AC:

```
powerprofilesctl set performance
tools/env/cpu.sh --dry-run up      # prints, for the owner to run as root: cpupower frequency-set -g performance
```

**Re-taken after (1) to (4)**, each with its command: the example sweeps of section 4 and every table of the validation report (O-091:
`python3 tools/bench/validate/validate.py all`, on a clean tree; its numbers replace the report's); the P2 report's numbers and the P1a
numbers (O-060: `OUT=$(mktemp -d); tools/report_p2_runs.sh $OUT`; `tools/compare_original/run.py --repeats 3`); then the P4 plan's rows that
need the environment: the sweeps of section 2 in `tools/bench/sweeps/` marked `needs owner hardware` (`tools/bench/run.py SWEEP --dry-run`
shows the check that fails until the state holds). If a `check` reports `FAIL` for a parameter that is as configured, the text `tc` or
`ethtool` printed is the bug report: the parser is `netem_parse` in `tools/env/netem.sh`.

Optional: `sudo sysctl -w kernel.perf_event_paranoid=1` so that the hardware counters include the kernel (O-046).

## 7. Findings of P3 and their state

| Finding | State | Where |
| --- | --- | --- |
| F-019 the plans started the loss shim with a duration it cannot read | fixed in P3-S6, regression | [regressions.md](../findings/regressions.md) |
| F-020 raw UDP rows of `loss_wide_shim` fail by timeout | **open**, confirmed (witness), the owner's choice (O-090) | [F-020](../findings/F-020-shim-overrun-raw-udp.md) |
| F-021 the receiver of a one-way flood failed `bounded_memory` | fixed (the verdict explains the library's confirmation entries, O-094); the retention of the entries is parked (O-095, M1) | [F-021](../findings/F-021-oneway-flood-memory.md) |
| F-022 one point of an iops sweep does not reproduce within 10 % | **open**, understood in part, not the harness (O-093) | [F-022](../findings/F-022-oneway-library-noise.md) |
| F-023 `stop()` returns false after a clean network part | **open**, reproduced in this stage and its cause shown (the loop of `context::stop()` asks `quiescent()` twice); not fixed (O-098) | [F-023](../findings/F-023-stop-sequence-tsan-flaky.md) |
| F-024 `stop_drains` ordered two threads by a 1 ms sleep | fixed, regression | [regressions.md](../findings/regressions.md) |
| F-025 the oracle judged a received message "never sent" before the sender had recorded its id (`large`, once in the gate of this close) | found and fixed in this stage, regression (`tests/test_oracle.cc`) | [F-025](../findings/F-025-oracle-received-before-sent.md) |

F-017 (the responder's CPU per message) was fixed at the start of P3 and is in the same register.

**F-023 in this stage.** The gate's single failure did not reproduce in 31 runs earlier; here `meson test -C build/tsan --no-rebuild
stop_sequence --repeat 40` failed 3 times, 60 direct runs failed once, and 105 runs in three copies beside the rest of the TSan suite
failed 3 times. The failing line was kept (meson's testlog; the other failures' output in the scratchpad of the run): a `stop(...)`
that returned false. Reproduction and cause are in the finding, the witness is `tools/witnesses/F-023/run.sh`. Until it is fixed the
ASan and TSan steps of the gate can fail on `stop_sequence` once in about thirty runs; a failure on one of the three checks named in the
finding is F-023, not a new finding.

**No wall-clock verdicts in the tests P3 added.** Checked by reading every `time`, `sleep` and clock call of the tests added since the
P2 close (`git diff ced4c62 HEAD -- tests ':!tests/bench/fixtures' | grep '^+' | grep -n 'sleep\|monotonic\|steady_clock\|perf_counter'`):
the remaining ones are polls with a deadline that only ends a hang (`stopped()` and the pid waits of `test_runner.py` and
`test_validate.py`), a stub that sleeps so that the runner can kill it (`fake_peer.py`), and CPU-time comparisons of two readers of one
process (`/proc` ticks against the scheduler's run time in `test_validate.py`, a share of the process's own CPU in the peer scenario
`responder_cpu_per_message`): none judges a rate or a duration by the wall clock. Rates and costs are judged only by the by-name
validation, which the gate never runs.

## 8. Open items and where they went

Moved up to the milestone ([m0-poc/README.md](../README.md), "From P3") and the [roadmap](../../roadmap.md):

* Owner-run: the environment cycle (O-067), the MTU script (O-061), the netem read-back (O-089), the performance profile (O-060); then the re-takes (O-091).
* Owner's choices that wait: O-079 (do the restart rows count under other rules?), O-090 (raw UDP through the shim: pace the senders or let the runner's limit follow the drain), O-093 (F-022: is the noisy point blocking?), O-095 (the retention of delivered entries, M1), O-098 (F-023: how `stop()` should settle).
* P4 items: the noise floor per point (P4-S1, O-085), the filter's delay flag and the hold-back option (O-069, O-074), the `optimized` variant (O-071).
* Physical hosts (O-005).
* Metrics `partly`: the CPU per request is computed by the report (O-084), not a peer field.

## 9. Gate

The closing commit's gate and the heavy suite: `./run_tests.sh` on commit `cab465e` (the last before this line): the first take failed one test, `stop_sequence` under ASan, at
`tests/test_stop.cc:190`, which is F-023 (the build's `testlog` kept the line); the second take passed every step ("all steps passed").
Earlier takes of this stage found and fixed three things before that: `large` failed once on the oracle's order (F-025), and the new
oracle test broke two rules of the gate (a byte vector, a finding id in a comment of a product file). `meson test -C build --suite heavy`
on the same commit: 5 of 5 passed. A docs-only line after them runs `tools/release_voice.sh` and the generators' `--check`.
