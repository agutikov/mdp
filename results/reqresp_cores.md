# reqresp_cores

Class `reqresp`; sweep file `tools/bench/sweeps/reqresp_cores.toml`; varied parameter `cores`; primary metric `messages_per_s` (msg/s).

Mode: orientation numbers included (`--orientation`). Runs: 75 in the numbers, 0 excluded, 0 not run, 0 damaged.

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
| commit | 382614a50500 |
| runs | 75 |

## Points

One row per variant and value: the median of the repeats that count, their smallest and largest, the interquartile range, and the spread by the sweep's own statistic (range / median, limit 10 %). A point with no eligible run has no numbers.

| value | variant | status | runs used / read | median | min .. max | IQR (q1 .. q3) | spread | rtt p50 us | rtt p99 us | rtt p99.9 us | cpu ns per request | commit |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | tcp_framed | orientation only | 5 / 5 | 95603 | 95401 .. 95702 | 95540 .. 95689 | 0.3% | 524.3 | 589.8 | 655.4 | 9729 | 382614a50500 |
| 2 | tcp_framed | orientation only | 5 / 5 | 143251 | 141801 .. 143867 | 141905 .. 143516 | 1.4% | 262.1 | 589.8 | 589.8 | 10631 | 382614a50500 |
| 4 | tcp_framed | orientation only | 5 / 5 | 146041 | 138594 .. 148467 | 142691 .. 146186 | 6.8% | 262.1 | 589.8 | 589.8 | 10615 | 382614a50500 |
| 8 | tcp_framed | orientation only | 5 / 5 | 150143 | 149623 .. 150420 | 149784 .. 150180 | 0.5% | 262.1 | 393.2 | 524.3 | 10514 | 382614a50500 |
| unrestricted | tcp_framed | orientation only | 5 / 5 | 150019 | 149533 .. 150331 | 149549 .. 150157 | 0.5% | 262.1 | 393.2 | 589.8 | 10532 | 382614a50500 |
| 1 | udp_mmsg | orientation only | 5 / 5 | 101689 | 101616 .. 101881 | 101616 .. 101839 | 0.3% | 524.3 | 589.8 | 720.9 | 9331 | 382614a50500 |
| 2 | udp_mmsg | orientation only | 5 / 5 | 190281 | 189244 .. 190670 | 190222 .. 190304 | 0.7% | 294.9 | 360.4 | 393.2 | 9867 | 382614a50500 |
| 4 | udp_mmsg | orientation only | 5 / 5 | 190616 | 184780 .. 191027 | 190125 .. 190889 | 3.3% | 294.9 | 360.4 | 393.2 | 9834 | 382614a50500 |
| 8 | udp_mmsg | orientation only | 5 / 5 | 190287 | 189800 .. 190671 | 189998 .. 190296 | 0.5% | 294.9 | 360.4 | 426.0 | 9874 | 382614a50500 |
| unrestricted | udp_mmsg | orientation only | 5 / 5 | 190193 | 189258 .. 190684 | 190106 .. 190389 | 0.8% | 294.9 | 360.4 | 491.5 | 9876 | 382614a50500 |
| 1 | unoptimized | orientation only | 5 / 5 | 37933 | 37124 .. 38514 | 37620 .. 38028 | 3.7% | 1180 | 3408 | 3932 | 18977 | 382614a50500 |
| 2 | unoptimized | orientation only | 5 / 5 | 31455 | 31301 .. 31786 | 31315 .. 31641 | 1.5% | 2359 | 3146 | 3408 | 23376 | 382614a50500 |
| 4 | unoptimized | orientation only | 5 / 5 | 28427 | 28251 .. 28516 | 28300 .. 28503 | 0.9% | 2621 | 2884 | 3146 | 28023 | 382614a50500 |
| 8 | unoptimized | orientation only | 5 / 5 | 30124 | 29821 .. 30421 | 29864 .. 30232 | 2.0% | 2621 | 3146 | 3408 | 30875 | 382614a50500 |
| unrestricted | unoptimized | orientation only | 5 / 5 | 30245 | 29853 .. 31372 | 30024 .. 30880 | 5.0% | 2359 | 3408 | 3670 | 33041 | 382614a50500 |

Median, min, max and IQR are of `messages_per_s`. Every column is in `reqresp_cores.csv`.

## Comparison with the reference variant

Ratio of the medians of `messages_per_s` against `unoptimized` at the same value. A ratio within the measured noise bound of 1 is printed as "within noise": 6 % for class `reqresp`, or the larger bound of a point that `noise.json` lists as noisier than its class (the column `bound`). The bound was taken: orientation only: AC on, platform_profile performance, governor powersave (intel_pstate active, energy_performance_preference performance, no_turbo 0) on the run's CPUs 2,4,6,8; msgsize_iops and msgsize_bulk at build a1763310baf1, cores_iops and reqresp_cores at 382614a (runner and validation fixes of this stage; the library and the baselines are the same sources).

| value | variant | against | ratio | bound | spread (variant) | spread (reference) | verdict |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | tcp_framed | unoptimized | 2.520 | 6 % | 0.3% | 3.7% | higher (orientation only) |
| 2 | tcp_framed | unoptimized | 4.554 | 6 % | 1.4% | 1.5% | higher (orientation only) |
| 4 | tcp_framed | unoptimized | 5.137 | 7 % | 6.8% | 0.9% | higher (orientation only) |
| 8 | tcp_framed | unoptimized | 4.984 | 6 % | 0.5% | 2.0% | higher (orientation only) |
| unrestricted | tcp_framed | unoptimized | 4.960 | 6 % | 0.5% | 5.0% | higher (orientation only) |
| 1 | udp_mmsg | unoptimized | 2.681 | 6 % | 0.3% | 3.7% | higher (orientation only) |
| 2 | udp_mmsg | unoptimized | 6.049 | 6 % | 0.7% | 1.5% | higher (orientation only) |
| 4 | udp_mmsg | unoptimized | 6.705 | 6 % | 3.3% | 0.9% | higher (orientation only) |
| 8 | udp_mmsg | unoptimized | 6.317 | 6 % | 0.5% | 2.0% | higher (orientation only) |
| unrestricted | udp_mmsg | unoptimized | 6.288 | 6 % | 0.8% | 5.0% | higher (orientation only) |

## Runs not in the numbers

None: every run read is in the numbers.

## Plots

![reqresp_cores throughput](plots/reqresp_cores.throughput.svg)

Source: `plots/reqresp_cores.throughput.plot.json`.

![reqresp_cores latency](plots/reqresp_cores.latency.svg)

Source: `plots/reqresp_cores.latency.plot.json`.

![reqresp_cores cpu](plots/reqresp_cores.cpu.svg)

Source: `plots/reqresp_cores.cpu.plot.json`.
