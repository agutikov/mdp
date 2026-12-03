# msgsize_iops

Class `iops`; sweep file `tools/bench/sweeps/msgsize_iops.toml`; varied parameter `size`; primary metric `messages_per_s` (msg/s).

Mode: orientation numbers included (`--orientation`). Runs: 124 in the numbers, 51 excluded, 0 not run, 0 damaged.

> **ORIENTATION ONLY: at least one run in the numbers below was taken off mains power or outside the performance profile, or with the --quick override. These are not results.**

## Environment fingerprint

What the runs in the numbers ran on.

| field | value |
| --- | --- |
| kernel | 7.3.4-3-MANJARO |
| cpu | Intel(R) Core(TM) i9-14900HX, 32 logical |
| governor | powersave x32 |
| power | profile performance, mains on |
| build | release O3 |
| interfaces | lo mtu 65536 |
| label | measurement host: AC power, profile=performance, governor=powersave |
| commit | 9ce03a2ba656, a1763310baf1, c473e7a49c9a |
| runs | 124 |

## Points

One row per variant and value: the median of the repeats that count, their smallest and largest, the interquartile range, and the spread by the sweep's own statistic (range / median, limit 10 %). A point with no eligible run has no numbers.

| value | variant | status | runs used / read | median | min .. max | IQR (q1 .. q3) | spread | rtt p50 us | rtt p99 us | rtt p99.9 us | cpu ns per message | commit |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 64B | iperf_tcp | no numbers | 0 / 5 | - | - | - | - | - | - | - | - | - |
| 128B | iperf_tcp | no numbers | 0 / 5 | - | - | - | - | - | - | - | - | - |
| 256B | iperf_tcp | no numbers | 0 / 5 | - | - | - | - | - | - | - | - | - |
| 512B | iperf_tcp | no numbers | 0 / 5 | - | - | - | - | - | - | - | - | - |
| 1KiB | iperf_tcp | no numbers | 0 / 5 | - | - | - | - | - | - | - | - | - |
| 64B | iperf_udp | no numbers | 0 / 5 | - | - | - | - | - | - | - | - | - |
| 128B | iperf_udp | no numbers | 0 / 5 | - | - | - | - | - | - | - | - | - |
| 256B | iperf_udp | no numbers | 0 / 5 | - | - | - | - | - | - | - | - | - |
| 512B | iperf_udp | no numbers | 0 / 5 | - | - | - | - | - | - | - | - | - |
| 1KiB | iperf_udp | no numbers | 0 / 5 | - | - | - | - | - | - | - | - | - |
| 64B | tcp_framed | orientation only | 5 / 5 | 616642 | 606354 .. 619397 | 611296 .. 618861 | 2.1% | - | - | - | 2206 | a1763310baf1 |
| 128B | tcp_framed | orientation only | 5 / 5 | 598240 | 570309 .. 605642 | 595182 .. 601116 | 5.9% | - | - | - | 2294 | a1763310baf1 |
| 256B | tcp_framed | orientation only | 5 / 5 | 580269 | 564476 .. 585851 | 573231 .. 583002 | 3.7% | - | - | - | 2401 | a1763310baf1 |
| 512B | tcp_framed | orientation only | 5 / 5 | 527472 | 521910 .. 536275 | 527471 .. 528841 | 2.7% | - | - | - | 2699 | a1763310baf1 |
| 1KiB | tcp_framed | orientation only | 5 / 5 | 467921 | 461598 .. 472412 | 465405 .. 469315 | 2.3% | - | - | - | 3225 | a1763310baf1 |
| 64B | udp_mmsg | orientation only | 5 / 5 | 986950 | 961000 .. 998667 | 975678 .. 996157 | 3.8% | - | - | - | 1318 | a1763310baf1 |
| 128B | udp_mmsg | orientation only | 5 / 5 | 960246 | 933558 .. 979207 | 953294 .. 960490 | 4.8% | - | - | - | 1433 | a1763310baf1 |
| 256B | udp_mmsg | orientation only | 5 / 5 | 918280 | 889295 .. 924637 | 913079 .. 923773 | 3.8% | - | - | - | 1545 | a1763310baf1 |
| 512B | udp_mmsg | orientation only | 5 / 5 | 857205 | 841833 .. 859281 | 850122 .. 858977 | 2.0% | - | - | - | 1693 | a1763310baf1 |
| 1KiB | udp_mmsg | orientation only | 5 / 5 | 696561 | 694266 .. 702074 | 695731 .. 698760 | 1.1% | - | - | - | 2078 | a1763310baf1 |
| 64B | udp_raw | orientation only | 5 / 5 | 890107 | 888826 .. 908255 | 889686 .. 894893 | 2.2% | - | - | - | 1481 | 9ce03a2ba656 |
| 128B | udp_raw | orientation only | 5 / 5 | 861217 | 857122 .. 865708 | 858978 .. 865556 | 1.0% | - | - | - | 1574 | 9ce03a2ba656 |
| 256B | udp_raw | orientation only | 5 / 5 | 815418 | 725983 .. 833483 | 814838 .. 815954 | 13.2% | - | - | - | 1705 | 9ce03a2ba656 |
| 512B | udp_raw | orientation only | 5 / 5 | 736154 | 698345 .. 742720 | 729944 .. 736809 | 6.0% | - | - | - | 1997 | 9ce03a2ba656 |
| 1KiB | udp_raw | orientation only | 5 / 5 | 616630 | 608950 .. 622734 | 614427 .. 617766 | 2.2% | - | - | - | 2495 | 9ce03a2ba656 |
| 64B | unoptimized | orientation only | 10 / 10 | 425203 | 422699 .. 428312 | 423892 .. 425657 | 1.3% | - | - | - | 4988 | a1763310baf1, c473e7a49c9a |
| 128B | unoptimized | orientation only | 10 / 10 | 424583 | 421218 .. 426927 | 423418 .. 424635 | 1.3% | - | - | - | 5061 | a1763310baf1, c473e7a49c9a |
| 256B | unoptimized | orientation only | 9 / 10 | 421277 | 418624 .. 424400 | 420350 .. 422644 | 1.4% | - | - | - | 5206 | a1763310baf1, c473e7a49c9a |
| 512B | unoptimized | orientation only | 10 / 10 | 407614 | 405125 .. 412305 | 406156 .. 409420 | 1.8% | - | - | - | 5566 | a1763310baf1, c473e7a49c9a |
| 1KiB | unoptimized | orientation only | 10 / 10 | 341759 | 327056 .. 346432 | 340661 .. 342870 | 5.7% | - | - | - | 6557 | a1763310baf1, c473e7a49c9a |

Median, min, max and IQR are of `messages_per_s`. Every column is in `msgsize_iops.csv`.

## Comparison with the reference variant

Ratio of the medians of `messages_per_s` against `unoptimized` at the same value. A ratio within the measured noise bound of 1 is printed as "within noise": 6 % for class `iops`, or the larger bound of a point that `noise.json` lists as noisier than its class (the column `bound`). The bound was taken: orientation only: AC on, platform_profile performance, governor powersave (intel_pstate active, energy_performance_preference performance, no_turbo 0) on the run's CPUs 2,4,6,8; msgsize_iops and msgsize_bulk at build a1763310baf1, cores_iops and reqresp_cores at 382614a (runner and validation fixes of this stage; the library and the baselines are the same sources).

| value | variant | against | ratio | bound | spread (variant) | spread (reference) | verdict |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 64B | tcp_framed | unoptimized | 1.450 | 6 % | 2.1% | 1.3% | higher (orientation only) |
| 128B | tcp_framed | unoptimized | 1.409 | 6 % | 5.9% | 1.3% | higher (orientation only) |
| 256B | tcp_framed | unoptimized | 1.377 | 6 % | 3.7% | 1.4% | higher (orientation only) |
| 512B | tcp_framed | unoptimized | 1.294 | 6 % | 2.7% | 1.8% | higher (orientation only) |
| 1KiB | tcp_framed | unoptimized | 1.369 | 9 % | 2.3% | 5.7% | higher (orientation only) |
| 64B | udp_mmsg | unoptimized | 2.321 | 6 % | 3.8% | 1.3% | higher (orientation only) |
| 128B | udp_mmsg | unoptimized | 2.262 | 6 % | 4.8% | 1.3% | higher (orientation only) |
| 256B | udp_mmsg | unoptimized | 2.180 | 6 % | 3.8% | 1.4% | higher (orientation only) |
| 512B | udp_mmsg | unoptimized | 2.103 | 6 % | 2.0% | 1.8% | higher (orientation only) |
| 1KiB | udp_mmsg | unoptimized | 2.038 | 17 % | 1.1% | 5.7% | higher (orientation only) |
| 64B | udp_raw | unoptimized | 2.093 | 6 % | 2.2% | 1.3% | higher (orientation only) |
| 128B | udp_raw | unoptimized | 2.028 | 6 % | 1.0% | 1.3% | higher (orientation only) |
| 256B | udp_raw | unoptimized | 1.936 | 6 % | 13.2% | 1.4% | higher (orientation only) |
| 512B | udp_raw | unoptimized | 1.806 | 6 % | 6.0% | 1.8% | higher (orientation only) |
| 1KiB | udp_raw | unoptimized | 1.804 | 9 % | 2.2% | 5.7% | higher (orientation only) |

## Runs not in the numbers

Listed, never hidden, never in a median.

| run | kind | reasons |
| --- | --- | --- |
| iperf_tcp.size=1024.r1.d590d3d3f6 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.size=1024.r2.45def96dbd | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.size=1024.r3.aa81725430 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.size=1024.r4.352d790a86 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.size=1024.r5.a83d748c28 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.size=128.r1.bca4d4a8d3 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.size=128.r2.3acf225271 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.size=128.r3.e1f19f5549 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.size=128.r4.4044bbce44 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.size=128.r5.edeecfdfdb | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.size=256.r1.b2addb35a4 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.size=256.r2.7a7e95ae4b | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.size=256.r3.d2ff27ca0b | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.size=256.r4.f1b6e680a0 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.size=256.r5.4e752121fc | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.size=512.r1.03f4a75d65 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.size=512.r2.8bf5249cb0 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.size=512.r3.ca811e04f5 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.size=512.r4.dfd0af25fd | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.size=512.r5.6ee00a9a70 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.size=64.r1.2f2d53d536 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.size=64.r2.c733892fa5 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.size=64.r3.ca8d48df98 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.size=64.r4.2b8c9f178a | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.size=64.r5.9ff613ecfd | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_udp.size=1024.r1.60d6aa3715 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_udp.size=1024.r2.b12056785e | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_udp.size=1024.r3.3fda9737e4 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_udp.size=1024.r4.ac7269d1d5 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_udp.size=1024.r5.bcb462bbef | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_udp.size=128.r1.79960fa688 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_udp.size=128.r2.4926d2ce3e | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_udp.size=128.r3.b534888b72 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_udp.size=128.r4.954320088c | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_udp.size=128.r5.7b38e2e1ea | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_udp.size=256.r1.b5a9ffecb8 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_udp.size=256.r2.9fc410d4d4 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_udp.size=256.r3.fd811be89a | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_udp.size=256.r4.ba6af5d460 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_udp.size=256.r5.4bcf49221b | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_udp.size=512.r1.4e7e1a710f | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_udp.size=512.r2.a4a57f58d6 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_udp.size=512.r3.2e243ab95b | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_udp.size=512.r4.55701043d8 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_udp.size=512.r5.d52101f64a | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_udp.size=64.r1.9d02c9ccf6 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_udp.size=64.r2.160eef482b | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_udp.size=64.r3.7ec954d9c8 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_udp.size=64.r4.f06d589afe | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_udp.size=64.r5.34e282f939 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| unoptimized.size=256.r5.dc12ba10ab | excluded | noisy_neighbour: other work used 20% of the run's CPUs before the start (limit 20%) |

## Plots

![msgsize_iops throughput](plots/msgsize_iops.throughput.svg)

Source: `plots/msgsize_iops.throughput.plot.json`.

![msgsize_iops cpu](plots/msgsize_iops.cpu.svg)

Source: `plots/msgsize_iops.cpu.plot.json`.
