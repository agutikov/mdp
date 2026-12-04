# Not run, not tested, and the commands

Label of every number: **orientation only, profile=balanced, governor=powersave**. Stage pages this section corresponds to: S9.

## Items that did not run, with the command that takes them

Every selected item ran.

## What is not in the suite

| id | why | by hand |
| --- | --- | --- |
| netem-readback | the netem read-back of the harness needs root and the namespaces | `sudo python3 tools/bench/validate/netem_readback.py` |
| probe-sleep-20us | the probe of B-1 builds a scratch copy of the tree with one constant changed and measures that build: the suite changes no source and builds only the tree under test | `the recipe of the entry B-1 of the bottleneck list; then python3 tools/profile/profile.py run reqresp_open64 --peer <scratch mdp_peer> --out runs/profiles/reqresp_open64.sleep20us.r1` |
| profile-kernel-side | kernel-side samples, lock contention and a system call count without strace's slowdown need root | `sudo sysctl -w kernel.perf_event_paranoid=1 && python3 tools/profile/profile.py run bulk_1mib_1k --force; sudo perf lock record -p PID -- sleep 5; sudo bpftrace -e 'tracepoint:syscalls:sys_enter_* /pid == PID/ { @[probe] = count(); }'` |
| drive-io | drive I/O is never run by the suite: the owner is asked first (no sweep or job reads or writes a drive) | `none` |
| compare-original | the pinned comparison of the preserved original against this tree is the tool of an earlier phase; the original enters the suite as the `original` variant of cores_iops | `python3 tools/compare_original/run.py --repeats 3` |
| not-tested | no sweep, tool or driver: framed TCP batching, cork and nodelay; udp_mmsg at 16 and 64 MiB; a TCP socket buffer above 128 KiB; one-way sizes between 1 KiB and 1 MiB; the message completion time as a distribution; a step-down of the offered load; fairness between unequal sources; N independent pairs on their own cores; eviction under load and a returning evicted peer; a reorder window beyond the timer; Gilbert-Elliott burst loss | `not tested` |

## How every number is re-taken

Every number of the section pages is read from `tables/<sweep>.csv` (the page of the sweep says how: the sweep's command, then the report command) or from a reader whose command is printed above its output; the readers are these `[[derive]]` entries of `tools/bench/suite.toml`:

| derive | command |
| --- | --- |
| `report-tables` | `python3 tools/bench/report.py <DATA>/runs --out <DATA>/report/tables --orientation --noise <DATA>/report/noise.json` |
| `noise-bound` | `python3 tools/bench/noise.py <DATA>/runs <DATA>/noise/take-b --sweeps msgsize_iops,msgsize_bulk,cores_iops,reqresp_cores --confirm <DATA>/noise/take-c --out <DATA>/report/noise.json --state 'orientation only, profile=balanced, governor=powersave' --source 'python3 tools/bench/suite.py report <DATA>'` |
| `ceilings-iops` | `python3 tools/bench/ceilings.py <DATA>/runs msgsize_iops --variants tcp_framed,udp_mmsg,udp_raw,iperf_tcp,iperf_udp` |
| `ceilings-bulk` | `python3 tools/bench/ceilings.py <DATA>/runs msgsize_bulk --variants tcp_framed,udp_mmsg,iperf_tcp` |
| `ceilings-tcp-buffer` | not produced here |
| `ceilings-cores` | `python3 tools/bench/ceilings.py <DATA>/runs cores_iops --variants tcp_framed,udp_mmsg,iperf_tcp` |
| `ceilings-reqresp-cores` | `python3 tools/bench/ceilings.py <DATA>/runs reqresp_cores --variants tcp_framed,udp_mmsg` |
| `calibration` | not produced here |
| `extras-primary` | `python3 tools/bench/extras.py <DATA>/runs reqresp_outstanding_mtu9000 --variants unoptimized` |
| `extras-bulk` | not produced here |
| `extras-iops` | `python3 tools/bench/extras.py <DATA>/runs msgsize_iops --variants unoptimized` |
| `extras-loss` | not produced here |
| `extras-load` | not produced here |
| `extras-duplication` | not produced here |
| `stalls-loss` | not produced here |
| `stalls-load` | not produced here |
| `stalls-load-oneway` | not produced here |
| `unfinished-loss` | not produced here |
| `overload` | not produced here |
| `overload-fairness` | not produced here |
| `scaling` | `python3 tools/bench/scaling.py <DATA>/runs reqresp_cores cores_iops` |
| `scaling-state` | `python3 tools/bench/scaling.py <DATA>/runs reqresp_cores cores_iops --state` |
| `recovery` | not produced here |
| `profile-rates` | not produced here |
| `profile-pictures` | not produced here |
| `bottleneck-ranking` | `python3 tools/bench/lib/suite_report.py ranking <DATA>/profiles` |
| `drift-guard` | `python3 tools/bench/lib/suite_report.py drift <DATA>/drift/start <DATA>/drift/end` |
| `anomaly-flags` | `python3 tools/bench/lib/suite_report.py flags <DATA>/runs` |
| `hypotheses` | `python3 tools/bench/lib/suite_report.py hypotheses <DATA>/runs` |
| `crossovers` | `python3 tools/bench/lib/suite_report.py crossovers <DATA>/runs --sweeps msgsize_iops,reqresp_outstanding_mtu9000,msgsize_bulk` |

The sweeps and the other items: `python3 tools/bench/suite.py plan` prints each item's command; the whole report again: `python3 tools/bench/suite.py report <DATA>` (`--check` compares byte for byte).
