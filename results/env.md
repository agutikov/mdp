# Environment characterization (P4-S1)

**ORIENTATION ONLY, profile=performance, governor=powersave.** Every number on this page was taken on this laptop with AC on and the
platform profile `performance` (the owner switched it from `balanced` before these runs), but the governor of the CPUs is still
`powersave`. The runner and the validation (`hostenv.power_state`, F-028) call a host a result only with mains power, the `performance`
profile **and** the `performance` governor on the run's CPUs, so every run carries the flag `power_state` and is `orientation_only`
(`bench.orientation_reasons`: *governor is powersave on the run's CPUs, not performance*); the report was run with `--orientation`.
Section 1 gives the state read and why it may matter little; the owner's command that would make the numbers results is in section 9.
Nothing was changed on the host.

Every table below is the output of the command above it (run from the repository root, on the commits named in section 6); a
re-take gives other numbers within the noise bound of section 7. The raw runs are git-ignored; the committed summaries are the
tables of `results/` (`python3 tools/bench/report.py runs --out results --orientation`, section 6).

## 1. The state of the host (read, never changed)

```
$ for f in /sys/class/power_supply/ACAD/online /sys/firmware/acpi/platform_profile /sys/devices/system/cpu/cpu0/cpufreq/scaling_governor /sys/devices/system/cpu/cpu0/cpufreq/energy_performance_preference /sys/devices/system/cpu/intel_pstate/status /sys/devices/system/cpu/intel_pstate/no_turbo /sys/devices/system/cpu/intel_pstate/max_perf_pct /sys/devices/system/cpu/cpu2/cpufreq/scaling_driver; do echo "${f#/sys/}: $(cat $f)"; done
class/power_supply/ACAD/online: 1
firmware/acpi/platform_profile: performance
devices/system/cpu/cpu0/cpufreq/scaling_governor: powersave
devices/system/cpu/cpu0/cpufreq/energy_performance_preference: performance
devices/system/cpu/intel_pstate/status: active
devices/system/cpu/intel_pstate/no_turbo: 0
devices/system/cpu/intel_pstate/max_perf_pct: 100
devices/system/cpu/cpu2/cpufreq/scaling_driver: intel_pstate
```

The same lines were read at the start and at the end of both measurement scripts of this stage (nothing changed in between).
`intel_pstate` is in `active` mode with hardware-managed P-states: the governor name `powersave` there is the driver's only
other policy, and the energy preference `performance` asks the hardware for the highest frequencies. The mean frequency of the
CPUs the library's threads ran on, read from sysfs every 20 ms in the noise check (section 7), was 4164 to 4390 MHz against a
5600 MHz maximum of those cores; turbo is allowed (`no_turbo` 0). Whether this is as good as the `performance` governor was not
measured, and the repository's rule does not ask the question: it wants the governor named `performance`. The numbers of the
P3 report were taken under `balanced` (the F-022 point reached 21 % there, section 7).

```
$ python3 tools/bench/run.py reqresp_cores --dry-run --only variant=tcp_framed --only value=4 --only repeat=1 | grep -E '^  (check|cpus)'
  check    tools/env/loopback.sh --governor any --profile any --no-ac check
  check    tools/env/cpu.sh --governor any --profile any --no-ac --app-cpu 2,4,6,8 check
  cpus     2,4,6,8 (budget 4); power: governor is powersave on the run's CPUs, not performance
```

The load average of the host (`uptime`) at the start of the first take, before the second and third scripts and at the end of the last was 1.36, 1.84 (15:32), 0.47 (15:44) and 1.82 (16:55): the owner's desktop session was open. The runner measures the busy share of the run's CPUs in the half second before each run and flags a neighbour above 20 % (`noisy_neighbour`); one run of the 340 of the stage's tables was left out for it, listed on its page.

## 2. The machine

```
$ lscpu | grep -E 'Model name|Thread|Core|Socket|^CPU\(s\)|NUMA|L1d|L1i|L2|L3|max MHz|min MHz'
CPU(s):                                  32
Model name:                              Intel(R) Core(TM) i9-14900HX
Thread(s) per core:                      2
Core(s) per socket:                      24
Socket(s):                               1
CPU(s) scaling MHz:                      24%
CPU max MHz:                             5800,0000
CPU min MHz:                             800,0000
L1d cache:                               896 KiB (24 instances)
L1i cache:                               1,3 MiB (24 instances)
L2 cache:                                32 MiB (12 instances)
L3 cache:                                36 MiB (1 instance)
NUMA node(s):                            1
NUMA node0 CPU(s):                       0-31
```

```
$ cat /sys/devices/cpu_core/cpus /sys/devices/cpu_atom/cpus; for c in 0 2 4 6 8 16; do echo "cpu$c siblings $(cat /sys/devices/system/cpu/cpu$c/topology/thread_siblings_list)"; done
0-15
16-31
cpu0 siblings 0-1
cpu2 siblings 2-3
cpu4 siblings 4-5
cpu6 siblings 6-7
cpu8 siblings 8-9
cpu16 siblings 16
```

```
$ for c in 2 16; do for i in 0 1 2 3; do d=/sys/devices/system/cpu/cpu$c/cache/index$i; echo "cpu$c L$(cat $d/level) $(cat $d/type) $(cat $d/size) shared by $(cat $d/shared_cpu_list)"; done; done
cpu2 L1 Data 48K shared by 2-3
cpu2 L1 Instruction 32K shared by 2-3
cpu2 L2 Unified 2048K shared by 2-3
cpu2 L3 Unified 36864K shared by 0-31
cpu16 L1 Data 32K shared by 16
cpu16 L1 Instruction 64K shared by 16
cpu16 L2 Unified 4096K shared by 16-19
cpu16 L3 Unified 36864K shared by 0-31
```

A hybrid processor: CPUs 0 to 15 are the 8 performance cores with two hardware threads each (SMT siblings: 0-1, 2-3, ... 14-15; L1d 48 KiB and L2 2 MiB per core),
CPUs 16 to 31 are 16 efficiency cores without SMT (L1d 32 KiB, a 4 MiB L2 per cluster of four). One socket, one NUMA
node, one 36 MiB L3 for everything. Kernel and memory:

```
$ uname -srm; free -m | sed -n 1,2p; ls /sys/devices/system/node | grep -c '^node'; cat /sys/devices/system/cpu/smt/control; cat /proc/sys/kernel/perf_event_paranoid
Linux 7.3.4-3-MANJARO x86_64
               total        used        free      shared  buff/cache   available
Mem:           31788       11837       12599        4246       11056       19951
1
on
2
```

## 3. Network: loopback, NICs, veth

```
$ ip -br link show; ip link show type veth; ip netns list | wc -l
lo               UNKNOWN        00:00:00:00:00:00 <LOOPBACK,UP,LOWER_UP> 
wlp8s0           UP             c0:35:32:e2:79:a5 <BROADCAST,MULTICAST,UP,LOWER_UP> 
docker0          DOWN           aa:92:97:ff:f2:8a <NO-CARRIER,BROADCAST,MULTICAST,UP> 
0
```

```
$ ip -d link show lo | sed -n 1,2p | cut -c1-200; tc qdisc show; echo "netem qdiscs: $(tc qdisc show | grep -c netem)"; ethtool -k lo | grep -E 'segmentation-offload|receive-offload|checksumming|scatter-gather:|tx-udp-segmentation'
1: lo: <LOOPBACK,UP,LOWER_UP> mtu 65536 qdisc noqueue state UNKNOWN mode DEFAULT group default qlen 1000
    link/loopback 00:00:00:00:00:00 brd 00:00:00:00:00:00 promiscuity 0 allmulti 0 minmtu 0 maxmtu 0 netns-immutable addrgenmode eui64 numtxqueues 1 numrxqueues 1 gso_max_size 65536 gso_max_segs 65535
qdisc noqueue 0: dev lo root refcnt 2 
qdisc noqueue 0: dev wlp8s0 root refcnt 2 
qdisc noqueue 0: dev docker0 root refcnt 2 
netem qdiscs: 0
rx-checksumming: on [fixed]
tx-checksumming: on
scatter-gather: on
	tx-scatter-gather: on [fixed]
tcp-segmentation-offload: on
generic-segmentation-offload: on
generic-receive-offload: on
large-receive-offload: off [fixed]
tx-udp-segmentation: on
```

```
$ tools/env/loopback.sh check; echo "exit $?"
ok: lo: MTU (65536)
ok: lo: root qdisc noqueue
info: lo offloads: tcp-segmentation-offload: on generic-segmentation-offload: on generic-receive-offload: on tx-udp-segmentation: on 
FAIL: governor is powersave x32, expected performance on every online CPU; set it: cpupower frequency-set -g performance (as root)
ok: platform profile performance
ok: ac online
cpu.sh check: 2 ok, 1 differ, 0 unavailable
FAIL: cpu.sh check differs (above)
loopback.sh check: 2 ok, 1 differ, 0 unavailable
exit 1
```

`lo`: MTU 65536, qdisc `noqueue`, no netem on any qdisc (the check `tools/env/loopback.sh` is what the runner runs before each run; it
fails here only on the governor line, which the runner relaxes and labels). The offloads of `lo` are readable (`ethtool -k lo`);
GSO and GRO are on and `large-receive-offload` is `off [fixed]`. The only physical interface is a wireless adapter
(`rtw89_8852ce`, `wlp8s0`) which no sweep uses; `docker0` is down. There is no veth pair and no network namespace, and the
agent creates none (host rules): **veth ceilings are not run (environment not confirmed, O-067)**. What the owner runs, and what is
taken afterwards, is in section 9. `net.core.rmem_max` is 4194304, so the socket-buffer rows above 4 MiB need the owner too.

```
$ sysctl net.core.rmem_max net.core.wmem_max net.core.netdev_max_backlog net.ipv4.udp_mem net.ipv4.tcp_rmem net.ipv4.tcp_wmem; iperf -v 2>&1 | head -1
net.core.rmem_max = 4194304
net.core.wmem_max = 4194304
net.core.netdev_max_backlog = 1000
net.ipv4.udp_mem = 756048	1008065	1512096
net.ipv4.tcp_rmem = 4096	131072	33554432
net.ipv4.tcp_wmem = 4096	16384	4194304
iperf version 2.2.1 (4 Nov 2024) pthreads
```

## 4. The benchmark build and the pinning scheme (every later stage)

* **Build**: `tools/bench_build.sh`, Meson `buildtype=release` in `build/bench-release` (GCC 16.2.1, `-O3`, `c++23`,
  `-D_GLIBCXX_ASSERTIONS=1`, no sanitizer, no LTO, `mdp_trace` off, `count_allocs` off), the same build type for every variant; the baselines
  (`tcp_framed`, `udp_mmsg`) are built by the same tree. The runner records the flags in every run's fingerprint and flags a build that is
  not release or has a sanitizer (`build_not_release`, `build_sanitizer`). The runs of `msgsize_iops`, `msgsize_bulk` are at commit
  `a1763310baf1` and those of `cores_iops`, `reqresp_cores` at `382614a50500` (the commits between touch only the runner, the validation
  and the findings: the library, the peer and the baselines are the same sources).
* **Pinning**: every process of a run is started `taskset -c CPUS` with the CPUs the runner chooses from the budget `cores`
  (one hardware thread per physical core, performance cores first, the core of CPU 0 last because interrupts land there; the runner
  itself outside the set on an efficiency core). The default budget of the sweeps is 4: **CPUs 2, 4, 6, 8**, no two of them SMT siblings
  (the siblings 3, 5, 7, 9 are left idle), all on performance cores, CPU 0 and its sibling free. The sets of the other budgets:

```
$ python3 - <<'EOF'
import os, sys
sys.path.insert(0, 'tools/bench')
from lib import hostenv
allowed = set(os.sched_getaffinity(0))
for n in (1, 2, 4, 8, 16, 32):
    cpus, notes, runner = hostenv.choose_cpus(n, allowed)
    print('budget %2d: %s%s%s' % (n, hostenv.format_cpulist(cpus), '   runner on %s' % runner if runner is not None else '   (the runner shares the set)', ('   ' + '; '.join(notes)) if notes else ''))
EOF
budget  1: 2   runner on 16
budget  2: 2,4   runner on 16
budget  4: 2,4,6,8   runner on 16
budget  8: 0,2,4,6,8,10,12,14   runner on 16
budget 16: 0,2,4,6,8,10,12,14,16,17,18,19,20,21,22,23   runner on 24   the performance cores are not enough: efficiency cores are used
budget 32: 0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31   (the runner shares the set)   fewer than 32 physical cores are available: hardware-thread siblings are used; the performance cores are not enough: efficiency cores are used
```

Budget 8 includes CPU 0 (the interrupt CPU) and budget 16 and above use efficiency cores and, at 32 (`unrestricted`, F-026), the SMT
siblings: those rows are read as such, not as "more of the same cores". The placement of every run is read back from `/proc`
into the record (`bench.placement`) and checked by `validate.py placement` (section 7).

## 5. Ceilings: raw loopback transports against message size and cores

What any MDP number is read against: the same payload, verification and summary as `mdp_peer` (`tcp_framed`, `udp_mmsg`: goodput at the
receiver, verified; `udp_mmsg` has no reliability), and iperf2 (`iperf -v` above: wire rate, no fill, no check, not eligible, one write
or datagram per call; `iperf_udp` sends one datagram per `sendto`, which is the 610 thousand a second it shows at every size). Class
`iops` is one-way messages of 64 B to 1 KiB, class `bulk` is one-way 1 MiB and 4 MiB messages, the primary workload is 4 KiB
request/response (Q-013). 4 CPUs (2, 4, 6, 8) unless the table varies the cores. Five repeats of 10 s (20 s for bulk) after a warm-up of 2 s (4 s). All rows
`orientation only`. Commands (the runs go to `runs/`; the tables below are `tools/bench/ceilings.py`, which counts the runs the report
leaves out because iperf2 is never eligible: a run counts when its only flags are the power state and a collector that could not
take its stability figure, and its verdicts hold; the verdicts of `tcp_framed` and `udp_mmsg` hold at 1 MiB and, for `tcp_framed`, at 4 MiB):

```
python3 tools/bench/run.py msgsize_iops --only variant=tcp_framed,udp_mmsg,iperf_tcp,iperf_udp,unoptimized
python3 tools/bench/run.py msgsize_bulk --only variant=tcp_framed,udp_mmsg,iperf_tcp,unoptimized
python3 tools/bench/run.py cores_iops   --only variant=tcp_framed,udp_mmsg,iperf_tcp,unoptimized
python3 tools/bench/run.py reqresp_cores
```

### 5.1 One-way messages against size (class `iops`; msg/s; GB/s of payload in the last column)

| size | variant | runs counted / read | median | min .. max | spread (range / median) | cpu ns per message | GB/s payload (median) |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 64B | iperf_tcp | 5 / 5 | 723444 | 715737 .. 772378 | 7.8 % | 1780 | 0.0463 |
| 64B | iperf_udp | 5 / 5 | 612805 | 612030 .. 614493 | 0.4 % | 1283 | 0.03922 |
| 64B | tcp_framed | 5 / 5 | 616642 | 606354 .. 619397 | 2.1 % | 2206 | 0.03947 |
| 64B | udp_mmsg | 5 / 5 | 986950 | 961000 .. 998667 | 3.8 % | 1318 | 0.06316 |
| 128B | iperf_tcp | 5 / 5 | 752943 | 685309 .. 754083 | 9.1 % | 1691 | 0.09638 |
| 128B | iperf_udp | 5 / 5 | 613003 | 612108 .. 616228 | 0.7 % | 1285 | 0.07846 |
| 128B | tcp_framed | 5 / 5 | 598240 | 570309 .. 605642 | 5.9 % | 2294 | 0.07657 |
| 128B | udp_mmsg | 5 / 5 | 960246 | 933558 .. 979207 | 4.8 % | 1433 | 0.1229 |
| 256B | iperf_tcp | 5 / 5 | 716794 | 685783 .. 744494 | 8.2 % | 1796 | 0.1835 |
| 256B | iperf_udp | 5 / 5 | 613440 | 612986 .. 616343 | 0.5 % | 1306 | 0.157 |
| 256B | tcp_framed | 5 / 5 | 580269 | 564476 .. 585851 | 3.7 % | 2401 | 0.1485 |
| 256B | udp_mmsg | 5 / 5 | 918280 | 889295 .. 924637 | 3.8 % | 1545 | 0.2351 |
| 512B | iperf_tcp | 5 / 5 | 705572 | 703054 .. 725627 | 3.2 % | 1820 | 0.3613 |
| 512B | iperf_udp | 5 / 5 | 613157 | 609881 .. 616390 | 1.1 % | 1338 | 0.3139 |
| 512B | tcp_framed | 5 / 5 | 527472 | 521910 .. 536275 | 2.7 % | 2699 | 0.2701 |
| 512B | udp_mmsg | 5 / 5 | 857205 | 841833 .. 859281 | 2.0 % | 1693 | 0.4389 |
| 1KiB | iperf_tcp | 5 / 5 | 667176 | 660534 .. 705069 | 6.7 % | 1969 | 0.6832 |
| 1KiB | iperf_udp | 5 / 5 | 613519 | 612293 .. 614130 | 0.3 % | 1390 | 0.6282 |
| 1KiB | tcp_framed | 5 / 5 | 467921 | 461598 .. 472412 | 2.3 % | 3225 | 0.4792 |
| 1KiB | udp_mmsg | 5 / 5 | 696561 | 694266 .. 702074 | 1.1 % | 2078 | 0.7133 |

`python3 tools/bench/ceilings.py runs msgsize_iops --variants tcp_framed,udp_mmsg,iperf_tcp,iperf_udp`

### 5.2 Large one-way messages (class `bulk`; GB/s of payload)

| size | variant | runs counted / read | median | min .. max | spread (range / median) | cpu ns per byte | GB/s payload (median) |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 1MiB | iperf_tcp | 5 / 5 | 15.3097 | 15.3065 .. 15.4633 | 1.0 % | 0.1049 | 15.31 |
| 1MiB | tcp_framed | 5 / 5 | 1.82261 | 1.80417 .. 1.83371 | 1.6 % | 1.047 | 1.823 |
| 1MiB | udp_mmsg | 5 / 5 | 0.664403 | 0.661976 .. 0.666934 | 0.7 % | 2.248 | 0.6644 |
| 4MiB | iperf_tcp | 5 / 5 | 14.7218 | 14.5017 .. 14.9687 | 3.2 % | 0.1114 | 14.72 |
| 4MiB | tcp_framed | 5 / 5 | 1.77861 | 1.77122 .. 1.8049 | 1.9 % | 1.07 | 1.779 |
| 4MiB | udp_mmsg | 0 / 5 | - | - | - | - | - |

`python3 tools/bench/ceilings.py runs msgsize_bulk --variants tcp_framed,udp_mmsg,iperf_tcp`. `udp_mmsg` at 4 MiB: every repeat fails the sender's `bounded_memory` verdict (133 MiB against a bound of 101 MiB for a program with no library; see F-027, which concerns the same point for the library), so it has no number.

### 5.3 Against the CPU budget (class `iops`, 1 KiB one-way; msg/s)

| cores | variant | runs counted / read | median | min .. max | spread (range / median) | cpu ns per message | GB/s payload (median) |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | iperf_tcp | 5 / 5 | 475233 | 467295 .. 489612 | 4.7 % | 1527 | 0.4866 |
| 1 | tcp_framed | 5 / 5 | 336356 | 328844 .. 336997 | 2.4 % | 2550 | 0.3444 |
| 1 | udp_mmsg | 5 / 5 | 406789 | 400050 .. 407159 | 1.7 % | 2171 | 0.4166 |
| 2 | iperf_tcp | 5 / 5 | 697651 | 673557 .. 717510 | 6.3 % | 1765 | 0.7144 |
| 2 | tcp_framed | 5 / 5 | 479078 | 463377 .. 484835 | 4.5 % | 3141 | 0.4906 |
| 2 | udp_mmsg | 5 / 5 | 710682 | 709584 .. 713876 | 0.6 % | 2030 | 0.7277 |
| 4 | iperf_tcp | 5 / 5 | 709366 | 692311 .. 725545 | 4.7 % | 1720 | 0.7264 |
| 4 | tcp_framed | 5 / 5 | 488517 | 478972 .. 490990 | 2.5 % | 3097 | 0.5002 |
| 4 | udp_mmsg | 5 / 5 | 724395 | 722874 .. 728226 | 0.7 % | 1999 | 0.7418 |
| 8 | iperf_tcp | 5 / 5 | 704287 | 690524 .. 726342 | 5.1 % | 1850 | 0.7212 |
| 8 | tcp_framed | 5 / 5 | 490199 | 479060 .. 495695 | 3.4 % | 3064 | 0.502 |
| 8 | udp_mmsg | 5 / 5 | 721676 | 719409 .. 725885 | 0.9 % | 2006 | 0.739 |
| unrestricted | iperf_tcp | 5 / 5 | 696558 | 695623 .. 710820 | 2.2 % | 1893 | 0.7133 |
| unrestricted | tcp_framed | 5 / 5 | 488042 | 470831 .. 492823 | 4.5 % | 3080 | 0.4998 |
| unrestricted | udp_mmsg | 5 / 5 | 722779 | 711490 .. 728963 | 2.4 % | 2012 | 0.7401 |

`python3 tools/bench/ceilings.py runs cores_iops --variants tcp_framed,udp_mmsg,iperf_tcp`

### 5.4 Primary workload, 4 KiB request/response, against the CPU budget (class `reqresp`; requests/s)

| cores | variant | runs counted / read | median | min .. max | spread (range / median) | cpu ns per message | GB/s payload (median) |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | tcp_framed | 5 / 5 | 95602.9 | 95400.9 .. 95702 | 0.3 % | 9729 | 0.3916 |
| 1 | udp_mmsg | 5 / 5 | 101689 | 101616 .. 101881 | 0.3 % | 9331 | 0.4165 |
| 2 | tcp_framed | 5 / 5 | 143251 | 141801 .. 143867 | 1.4 % | 1.063e+04 | 0.5868 |
| 2 | udp_mmsg | 5 / 5 | 190281 | 189244 .. 190670 | 0.7 % | 9867 | 0.7794 |
| 4 | tcp_framed | 5 / 5 | 146041 | 138594 .. 148467 | 6.8 % | 1.061e+04 | 0.5982 |
| 4 | udp_mmsg | 5 / 5 | 190616 | 184780 .. 191027 | 3.3 % | 9834 | 0.7808 |
| 8 | tcp_framed | 5 / 5 | 150143 | 149623 .. 150420 | 0.5 % | 1.051e+04 | 0.615 |
| 8 | udp_mmsg | 5 / 5 | 190287 | 189800 .. 190671 | 0.5 % | 9874 | 0.7794 |
| unrestricted | tcp_framed | 5 / 5 | 150019 | 149533 .. 150331 | 0.5 % | 1.053e+04 | 0.6145 |
| unrestricted | udp_mmsg | 5 / 5 | 190193 | 189258 .. 190684 | 0.8 % | 9876 | 0.779 |

`python3 tools/bench/ceilings.py runs reqresp_cores --variants tcp_framed,udp_mmsg` (64 requests open; the round trips of these rows are in `results/reqresp_cores.md`)

**Reading** (each figure is a row above). On loopback with 4 CPUs the raw one-way ceiling for small messages is about 0.99 million messages a second
for `udp_mmsg` (64 B; 32 datagrams per call), 0.62 million for the verified framed TCP, and 0.61 and 0.72 million for iperf2's UDP and TCP, falling
with the size as the bytes cost (1 KiB: 0.70, 0.47, 0.61 and 0.67 million). For large messages iperf2's TCP reaches 15.3 GB/s of unverified wire rate where the
verified `tcp_framed` reaches 1.82 GB/s and `udp_mmsg` 0.66 GB/s: the baselines, which fill, number and check every byte (header, fill and CRC-32 of the payload), spend about
1 ns of CPU per byte against 0.10 ns for iperf2, which does none of it (how much of the difference is the CRC was not separated), so a goodput number that verifies is read against the
framed rows and the wire rate is a bound nothing that checks its data approaches. The rates stop growing at two CPUs (one-way 1 KiB: `udp_mmsg` 0.71 million at 2, 0.72 at 4
and 8; `tcp_framed` 0.48, 0.49, 0.49): one process of each side saturates a core, so a budget above two is spare for the baselines. The 4 KiB
request/response ceiling with 64 requests open is 0.19 million requests a second for `udp_mmsg` and 0.14 to 0.15 million for `tcp_framed` from 2 CPUs up
(0.10 and 0.096 million at one CPU). For orientation only, the library's rows of the same sweeps (`results/`; not a comparison, that is S2 and S3): 4 KiB request/response 28 to 38 thousand
requests a second, one-way 64 B to 1 KiB 0.34 to 0.43 million messages a second, 1 MiB 0.75 GB/s, and no number at 4 MiB (F-027).

## 6. How the runs were taken

Nothing else heavy ran during the sweeps (the agent's own work in between was reading and short tests; the load before each run is recorded; the desktop session of the host was open, the runner
measures the busy share of the run's CPUs before a run and flags above 20 %). Sweeps at the sweep file's own spec (5 repeats, 10 s load, 2 s warm-up; bulk 20 s and 4 s), no `--quick`;
the invocation that met `unrestricted` died with a traceback after its first repeat (F-026, fixed) and both `cores` sweeps were taken again from the start
on the fixing commit. The commands, in order (the runner skips complete runs; `S` is a scratch folder outside the repository):

```
# take A: the tables of results/ (runs/ of the repository, git-ignored)
python3 tools/bench/run.py msgsize_iops --only variant=tcp_framed,udp_mmsg,iperf_tcp,iperf_udp,unoptimized
python3 tools/bench/run.py msgsize_bulk --only variant=tcp_framed,udp_mmsg,iperf_tcp,unoptimized
python3 tools/bench/run.py cores_iops   --only variant=tcp_framed,udp_mmsg,iperf_tcp,unoptimized      # commit 382614a
python3 tools/bench/run.py reqresp_cores                                                              # commit 382614a
# take B: the same sweeps again, a part of their points, another invocation (commit a1763310baf1)
python3 tools/bench/run.py msgsize_iops --runs-dir $S/runs-confirm --tag confirm --only variant=tcp_framed,udp_mmsg,iperf_tcp,iperf_udp,unoptimized --only value=64B,1KiB
python3 tools/bench/run.py msgsize_bulk --runs-dir $S/runs-confirm --tag confirm --only variant=tcp_framed,udp_mmsg,iperf_tcp,unoptimized --only value=1MiB
python3 tools/bench/run.py cores_iops   --runs-dir $S/runs-confirm --tag confirm --only variant=tcp_framed,udp_mmsg,iperf_tcp,unoptimized --only value=1,4
python3 tools/bench/run.py reqresp_cores --runs-dir $S/runs-confirm --tag confirm --only value=1,4
# take C: the confirming re-run after the bound was derived (commit 382614a)
python3 tools/bench/run.py msgsize_iops --runs-dir $S/runs-confirm2 --tag confirm2 --only variant=tcp_framed,udp_mmsg,unoptimized --only value=64B,1KiB
python3 tools/bench/run.py msgsize_bulk --runs-dir $S/runs-confirm2 --tag confirm2 --only variant=tcp_framed,udp_mmsg,unoptimized --only value=1MiB
python3 tools/bench/run.py cores_iops   --runs-dir $S/runs-confirm2 --tag confirm2 --only variant=tcp_framed,udp_mmsg,unoptimized --only value=1,4
python3 tools/bench/run.py reqresp_cores --runs-dir $S/runs-confirm2 --tag confirm2 --only value=1,4
# calibrations (section 8), run into runs/ and moved aside
python3 tools/bench/run.py reqresp_offered_load --only repeat=1
python3 tools/bench/run.py offered_load_iops --only repeat=1
# the committed tables
python3 tools/bench/report.py runs --out results --orientation          # runs/ holding the four sweeps of take A only
python3 tools/bench/report.py runs --out results --orientation --check  # byte for byte
```

Which runs are in the tables (runs used, left out and why, per sweep; the left-out runs are listed on each page, `results/<sweep>.md`):

```
$ python3 tools/bench/report.py runs --out /tmp/p4s1-recheck --orientation | grep 'class'; rm -rf /tmp/p4s1-recheck
cores_iops                         class iops     20 points; runs: 75 used, 25 excluded, 0 not run, 0 damaged; ORIENTATION ONLY
msgsize_bulk                       class bulk     8 points; runs: 20 used, 20 excluded, 0 not run, 0 damaged; ORIENTATION ONLY
msgsize_iops                       class iops     25 points; runs: 74 used, 51 excluded, 0 not run, 0 damaged; ORIENTATION ONLY
reqresp_cores                      class reqresp  15 points; runs: 75 used, 0 excluded, 0 not run, 0 damaged; ORIENTATION ONLY
```

Left out of the numbers: the iperf2 runs (never eligible: flag `collector_missing`, their stability figure needs 3 samples of a one-line
series), the library at 4 MiB (`verdict_failed`: F-027), `udp_mmsg` at 4 MiB (`verdict_failed`: bounded_memory, see above), and one library run of `msgsize_iops` at 256 B
(`noisy_neighbour`: the desktop session used the run's CPUs). Every other run of the four sweeps is in the tables; `original` is not in these sweeps' variants here.
The fingerprint, build commit, sweep file, repeat count and spread of every row are on the page of the sweep (`results/*.md`, `results/*.csv`).

## 7. The noise floor

Method, in `tools/bench/noise.py` and `results/noise.json` (`method`): the spread of a point is (largest - smallest) / median of its repeats
in one take (the statistic of the sweeps' `[spread]` tables); the drift of a point is how far its median moved when the point was taken
again in another invocation; the bound of a class is the larger of the 95th percentiles (nearest rank) of its points' spreads and drifts, rounded up to a whole percent. Two medians of one point
that differ by less than the bound are not told from noise; the reports print such a ratio "within noise". Takes A and B give the bound; take C
(a third invocation, after the bound was derived) is held to it. The coefficient of variation is recorded beside it.

```
$ python3 tools/bench/noise.py $S/takeA $S/runs-confirm --confirm $S/runs-confirm2 --state ... --source ... --point msgsize_iops:unoptimized:1KiB:9:... --out results/noise.json   # S: the folders of section 6; the file is results/noise.json
(the file is committed; `python3 -m json.tool results/noise.json` prints it)
```

| class | points (spreads) | spread median | spread p95 | spread max | drifts | drift p95 | drift max | CV median | CV max | **bound** |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| `reqresp` | 21 | 1.20 % | 5.02 % | 6.76 % | 6 | 2.47 % | 2.47 % | 0.54 % | 2.66 % | **6 %** |
| `iops` | 42 | 2.44 % | 5.91 % | 16.35 % | 12 | 3.89 % | 3.89 % | 0.97 % | 7.17 % | **6 %** |
| `bulk` | 7 | 1.37 % | 1.89 % | 1.89 % | 3 | 4.24 % | 4.24 % | 0.57 % | 0.74 % | **5 %** |

Points the class bound does not cover (each with its own bound in the file, and a point that is listed takes the larger of its own and its class's bound on either side of a comparison):

| sweep | variant | value | bound | spreads in the takes | drifts | why |
| --- | --- | --- | --- | --- | --- | --- |
| cores_iops | unoptimized | 2 | 10 % | 9.5 % | - | spread or drift above its class's bound in a take |
| msgsize_iops | udp_mmsg | 1KiB | 17 % | 1.1 %, 16.4 % | 3.0 % | spread or drift above its class's bound in a take |
| msgsize_iops | unoptimized | 1KiB | 9 % | - | - | F-022: bimodal in earlier takes (21 % over nine repeats under the balanced profile); three takes of validate.py noise under this state gave 5.7, 8.7 and 6.0 % over nine repeats |
| reqresp_cores | tcp_framed | 4 | 7 % | 6.8 %, 3.5 % | 0.6 % | spread or drift above its class's bound in a take |

**Confirmation** (take C, the three baselines and the library at 64 B and 1 KiB of `msgsize_iops`, 1 MiB of `msgsize_bulk`, 1 and 4 CPUs of `cores_iops` and `reqresp_cores`, a fresh invocation after the bound was derived): 21 points
compared with take A, 21 within their bound, 0 outside.

**The bound is a single number per class**: `reqresp` 6 %, `iops` 6 %, `bulk` 5 %; the reports use it (`results/*.compare.csv`: the column `noise_bound_percent` and its source). Limits of the bound: the `bulk` class rests on 7 points and 3 drifts
(1 MiB of the three variants and 4 MiB of `tcp_framed`; the library is not in 4 MiB, F-027), so its 5 % is the largest drift seen, not a percentile of many; the first take of a point
under another host state (the governor, the load of the desktop) is not covered; a comparison of numbers taken in two invocations on different days is read with the drift column, not with the spread.

### F-022, the bimodal point

The library's one-way 1 KiB point of `msgsize_iops` (`unoptimized`) varied 21 % over nine repeats under the `balanced` profile, in two clusters of rate
(about 257 to 262 and 306 to 312 thousand messages a second), with the CPU time per message steady. It is not hidden here: under this state it was **not
reproduced** in the three takes of the by-name check below (nine repeats each: 5.7 %, 8.7 %, 6.0 %; one more take stopped at a failed run, F-029) and in the five repeats of the full sweeps (4.6 % in take A), and
the mean frequency of its CPUs was 4.16 to 4.39 GHz. The point is listed in `noise.json` with a bound of 9 %, the largest spread of its nine-repeat takes, rounded up, and the
finding stays open (one host state, three takes: the cause is not understood, and it may come back under another state). The same family shows at `cores_iops` 2 CPUs (library, 9.5 %) and in the
calibrations of the library's one-way rate (9.8 % over seven, section 8).

```
$ python3 tools/bench/validate/validate.py noise   # run in four takes; the one shown is the take of 8.7 %
invocation  repeat   msg/s  mean MHz of the CPUs  msg/s per MHz  cpu ns/msg
N1               1  360691                  4250           84.9        6131
N1               2  369913                  4421           83.7        6142
N1               3  349360                  4307           81.1        6215
N2               1  352894                  4161           84.8        6204
N2               2  378885                  4411           85.9        6208
N2               3  370974                  4365           85.0        6081
N3               1  348086                  4259           81.7        6390
N3               2  351299                  4293           81.8        6104
N3               3  350545                  4295           81.6        6172

range / median over the 9 repeats: rate 8.7 %; rate per MHz 5.7 %
PASS: nine repeats were taken
PASS: the repeats of this point agree within the sweep's 10 % range / median (8.7 %)
```

The by-name validation checks of the harness (`python3 tools/bench/validate/validate.py all`, taken on the tree of commit `382614a`, outputs in the scratchpad of the stage; the text of
each is the standard output of the command):

| check | result under this state |
| --- | --- |
| `calibrate` | the cost per request recovered within 10 % at both queue depths (+0.9 to +5.9 %), CPU of a process equal to `/proc` to the tick; **one run of 36 was left out** (flag `collector_missing`: the collectors' stability figure of one requester, "t_ms does not increase") so a point had 5 of 6 runs: the check line failed on the count, the recovery lines passed |
| `loss` | passed: the library's filter and the shim read back 1, 5, 20 % within 5 standard deviations |
| `placement` | passed: the budget 2,4,6,8, no two siblings, the runner outside it; refusals of a short list and of a CPU that does not exist |
| `warmup` | passed: steady stub 9053 against 9032 req/s with and without warm-up; the ramp is seen without it (6568 against a known 6557) |
| `repro` | passed: two invocations agree at 6 of 6 points of `msgsize_iops` (largest difference 1.27 %) and 2 of 2 of `reqresp_loss` (2.14 %); noise floor of those 3-repeat points: median 4.0 %, largest 7.9 % |
| `noise` | the nine-repeat point above; **ended with a traceback in the first take** (a run failed to build its record: F-029) |
| `netem` | the dry run only (root, owner: O-067) |

Two defects of the harness were found by these runs and fixed before the takes of section 6 that follow them: F-026 (the sweeps) and F-028 (the validation: its label ignored the governor and a take counted the runs of an earlier one; the first take of `validate.py all` failed three lines for that reason).

## 8. Calibrated reference rates for the offered-load sweeps

The runner's `calibrate` driver runs the same point and variant closed-loop (`offered_load = max`) and takes its mean rate as the 100 % of an offered load (`--reference N msg/s` in the
command line of the run). It calibrates once per point, so each of the seven offered-load values of a variant has its own calibration of the same quantity: the table gives all seven.
The median column is the reference per class and variant a later stage reads an offered load against; the range of the seven is the repeatability of the calibration itself.
Calibrated with `python3 tools/bench/run.py reqresp_offered_load --only repeat=1` and `offered_load_iops --only repeat=1` (one repeat of every point; the runs are not in `results/`):


### `reqresp_offered_load`: the closed-loop rate the runner calibrates for 100 % (one calibration per offered-load value of a variant)

| variant | calibrations | median msg/s | min .. max | range / median | per value (msg/s) |
| --- | --- | --- | --- | --- | --- |
| tcp_framed | 7 | 147012 | 145939 .. 149194 | 2.2 % | 10.0: 147358, 25.0: 146858, 50.0: 149194, 75.0: 146727, 90.0: 148900, 100.0: 147012, overload: 145939 |
| udp_mmsg | 7 | 191061 | 187126 .. 191405 | 2.2 % | 10.0: 190864, 25.0: 191405, 50.0: 191333, 75.0: 187126, 90.0: 191061, 100.0: 191273, overload: 190553 |
| unoptimized | 7 | 28683.6 | 28579.2 .. 28840.8 | 0.9 % | 10.0: 28717, 25.0: 28841, 50.0: 28668, 75.0: 28603, 90.0: 28579, 100.0: 28703, overload: 28684 |

### `offered_load_iops`: the closed-loop rate the runner calibrates for 100 % (one calibration per offered-load value of a variant)

| variant | calibrations | median msg/s | min .. max | range / median | per value (msg/s) |
| --- | --- | --- | --- | --- | --- |
| iperf_udp | 7 | 609315 | 608144 .. 610127 | 0.3 % | 10.0: 609274, 25.0: 610127, 50.0: 609351, 75.0: 609428, 90.0: 608245, 100.0: 609315, overload: 608144 |
| tcp_framed | 7 | 487011 | 481188 .. 489041 | 1.6 % | 10.0: 488948, 25.0: 481188, 50.0: 482421, 75.0: 489041, 90.0: 487011, 100.0: 482812, overload: 488644 |
| udp_mmsg | 7 | 722357 | 712845 .. 731234 | 2.5 % | 10.0: 723959, 25.0: 731234, 50.0: 721498, 75.0: 719733, 90.0: 722357, 100.0: 712845, overload: 725834 |
| unoptimized | 7 | 325165 | 307673 .. 339580 | 9.8 % | 10.0: 325165, 25.0: 339580, 50.0: 307673, 75.0: 313078, 90.0: 314140, 100.0: 339339, overload: 336714 |

`python3 tools/bench/ceilings.py runs reqresp_offered_load offered_load_iops --calibration` (the folders of the two sweeps in `runs/`)

Per class: **`reqresp`** (4 KiB, 64 open, 4 CPUs, MTU 9000): library 28.7 thousand, `tcp_framed` 147 thousand, `udp_mmsg` 191 thousand requests a second. **`iops`** (one-way 1 KiB, 4 CPUs):
library 325 thousand (the seven calibrations range 9.8 %, the F-022 family: a 100 % that is itself +-5 %), `tcp_framed` 487 thousand, `udp_mmsg` 722 thousand, iperf2 UDP 609 thousand messages a second.
**`bulk`**: no offered-load sweep exists for the class; an offered load of large messages would be calibrated the same way from `msgsize_bulk` (1 MiB: library 0.75 GB/s, `tcp_framed` 1.82 GB/s). These calibrations are at commit `a1763310baf1`,
orientation only, and are re-taken by the sweeps themselves in S5; a calibration is cached under the run's folder and is not shared between values, so two points of one sweep can have a different 100 %.

## 9. Not run, defaults and what the owner runs

* **veth ceilings, MTU 1500 and 9000 as veth MTUs, offloads off, socket buffers above 4 MiB, netem**: not run (environment not confirmed, O-067). The owner's cycle is in `plans/m0-poc/p3-bench-infra/report.md`, section 6; after it:
  `python3 tools/bench/run.py mtu_netns`, `reqresp_outstanding_netns`, `offload_iops`, `sockbuf_iops` and `reqresp_sockbuf` (the ceilings over veth are those of `tcp_framed` and `udp_mmsg`; the iperf2 variants exist in the loopback sweeps and in `sockbuf_iops`, which needs the buffer limits raised).
* **The governor.** To make the numbers of this page results (the runner reads, never sets), as the owner, on AC: `sudo cpupower frequency-set -g performance` (without `cpupower`: `echo performance | sudo tee /sys/devices/system/cpu/cpu*/cpufreq/scaling_governor`);
  `tools/env/cpu.sh --dry-run up` prints it. Then re-take this stage's sweeps (the commands of section 6) and `python3 tools/bench/validate/validate.py all`, and derive `noise.json` again.
* **Raw UDP through the loss shim** (F-020, O-090) and the restart rows: not part of this stage.
* The hardware counters that include the kernel need `sudo sysctl -w kernel.perf_event_paranoid=1` (currently 2; O-046).

## 10. Findings of this stage

F-026 (runner crash on `unrestricted`, fixed), F-028 (validation label and stale runs, fixed), F-027 (library sender memory at 4 MiB, open), F-029 (a run's record fails the series against the collectors' peak, open) and the state of F-022 above; register: `plans/m0-poc/findings/README.md`.
