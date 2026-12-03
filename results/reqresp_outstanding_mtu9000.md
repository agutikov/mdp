# reqresp_outstanding_mtu9000

Class `reqresp`; sweep file `tools/bench/sweeps/reqresp_outstanding_mtu9000.toml`; varied parameter `outstanding`; primary metric `messages_per_s` (msg/s).

Mode: orientation numbers included (`--orientation`). Runs: 175 in the numbers, 9 excluded, 11 not run, 0 damaged.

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
| commit | c473e7a49c9a |
| runs | 175 |

## Points

One row per variant and value: the median of the repeats that count, their smallest and largest, the interquartile range, and the spread by the sweep's own statistic (range / median, limit 10 %). A point with no eligible run has no numbers.

| value | variant | status | runs used / read | median | min .. max | IQR (q1 .. q3) | spread | rtt p50 us | rtt p99 us | rtt p99.9 us | cpu ns per request | commit |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | tcp_framed | orientation only | 5 / 5 | 62473 | 62269 .. 62612 | 62464 .. 62482 | 0.5% | 14.34 | 18.43 | 32.77 | 14482 | c473e7a49c9a |
| 2 | tcp_framed | orientation only | 5 / 5 | 85063 | 84490 .. 85259 | 85003 .. 85183 | 0.9% | 20.48 | 24.57 | 40.96 | 12821 | c473e7a49c9a |
| 4 | tcp_framed | orientation only | 5 / 5 | 101632 | 101106 .. 102200 | 101239 .. 101891 | 1.1% | 28.67 | 40.96 | 53.25 | 11974 | c473e7a49c9a |
| 8 | tcp_framed | orientation only | 5 / 5 | 114467 | 113380 .. 116484 | 114270 .. 115566 | 2.7% | 45.05 | 73.73 | 131.1 | 11228 | c473e7a49c9a |
| 16 | tcp_framed | orientation only | 5 / 5 | 119313 | 118224 .. 124884 | 119266 .. 123047 | 5.6% | 81.92 | 147.5 | 245.8 | 10789 | c473e7a49c9a |
| 32 | tcp_framed | orientation only | 5 / 5 | 131579 | 126432 .. 137892 | 128862 .. 135781 | 8.7% | 163.8 | 294.9 | 360.4 | 10757 | c473e7a49c9a |
| 64 | tcp_framed | orientation only | 5 / 5 | 146353 | 145156 .. 147280 | 146316 .. 147090 | 1.5% | 262.1 | 524.3 | 589.8 | 10633 | c473e7a49c9a |
| 128 | tcp_framed | orientation only | 5 / 5 | 145784 | 139067 .. 146213 | 144437 .. 145885 | 4.9% | 524.3 | 917.5 | 1180 | 10592 | c473e7a49c9a |
| 256 | tcp_framed | orientation only | 5 / 5 | 143624 | 143397 .. 144112 | 143403 .. 144029 | 0.5% | 1180 | 1442 | 1573 | 10234 | c473e7a49c9a |
| 512 | tcp_framed | orientation only | 5 / 5 | 151162 | 151105 .. 152042 | 151141 .. 151312 | 0.6% | 2097 | 2621 | 2884 | 10501 | c473e7a49c9a |
| 1024 | tcp_framed | orientation only | 5 / 5 | 156170 | 155226 .. 156227 | 156011 .. 156215 | 0.6% | 3932 | 4719 | 5243 | 10375 | c473e7a49c9a |
| 2048 | tcp_framed | orientation only | 5 / 5 | 160681 | 160575 .. 160894 | 160673 .. 160783 | 0.2% | 7340 | 9437 | 12496 | 9863 | c473e7a49c9a |
| 4096 | tcp_framed | no numbers | 0 / 5 | - | - | - | - | - | - | - | - | - |
| 1 | udp_mmsg | orientation only | 5 / 5 | 65091 | 64839 .. 65169 | 64992 .. 65134 | 0.5% | 13.31 | 18.43 | 36.86 | 14353 | c473e7a49c9a |
| 2 | udp_mmsg | orientation only | 5 / 5 | 85944 | 85702 .. 86962 | 85742 .. 86566 | 1.5% | 20.48 | 24.57 | 40.96 | 12171 | c473e7a49c9a |
| 4 | udp_mmsg | orientation only | 5 / 5 | 153201 | 147258 .. 158102 | 152346 .. 155376 | 7.1% | 20.48 | 36.86 | 45.05 | 10991 | c473e7a49c9a |
| 8 | udp_mmsg | orientation only | 5 / 5 | 176760 | 171836 .. 177805 | 176170 .. 177192 | 3.4% | 36.86 | 65.53 | 73.73 | 10501 | c473e7a49c9a |
| 16 | udp_mmsg | orientation only | 5 / 5 | 178669 | 176792 .. 181144 | 178591 .. 180878 | 2.4% | 73.73 | 131.1 | 147.5 | 10230 | c473e7a49c9a |
| 32 | udp_mmsg | orientation only | 5 / 5 | 185080 | 179284 .. 187279 | 183013 .. 187220 | 4.3% | 147.5 | 262.1 | 294.9 | 9956 | c473e7a49c9a |
| 64 | udp_mmsg | orientation only | 5 / 5 | 189600 | 178876 .. 190030 | 189492 .. 189640 | 5.9% | 294.9 | 360.4 | 393.2 | 9892 | c473e7a49c9a |
| 128 | udp_mmsg | orientation only | 5 / 5 | 190584 | 188171 .. 190869 | 190519 .. 190624 | 1.4% | 393.2 | 655.4 | 720.9 | 9859 | c473e7a49c9a |
| 256 | udp_mmsg | orientation only | 5 / 5 | 190721 | 189795 .. 191308 | 190328 .. 190936 | 0.8% | 720.9 | 1442 | 1442 | 9832 | c473e7a49c9a |
| 512 | udp_mmsg | orientation only | 5 / 5 | 191927 | 191475 .. 192350 | 191613 .. 192050 | 0.5% | 1442 | 2884 | 2884 | 9782 | c473e7a49c9a |
| 1024 | udp_mmsg | no numbers | 0 / 4 | - | - | - | - | - | - | - | - | - |
| 1 | unoptimized | orientation only | 5 / 5 | 734.7 | 722.0 .. 743.1 | 734.5 .. 736.4 | 2.9% | 1180 | 2359 | 2359 | 223864 | c473e7a49c9a |
| 2 | unoptimized | orientation only | 5 / 5 | 1413 | 1384 .. 1428 | 1404 .. 1426 | 3.1% | 1180 | 2359 | 2359 | 152620 | c473e7a49c9a |
| 4 | unoptimized | orientation only | 5 / 5 | 2654 | 2645 .. 2674 | 2650 .. 2668 | 1.1% | 1180 | 2359 | 2537 | 104456 | c473e7a49c9a |
| 8 | unoptimized | orientation only | 5 / 5 | 4861 | 4854 .. 4892 | 4861 .. 4885 | 0.8% | 1311 | 2621 | 2621 | 75203 | c473e7a49c9a |
| 16 | unoptimized | orientation only | 5 / 5 | 8732 | 8654 .. 8814 | 8713 .. 8801 | 1.8% | 2359 | 2884 | 2884 | 52382 | c473e7a49c9a |
| 32 | unoptimized | orientation only | 5 / 5 | 15974 | 15869 .. 16008 | 15900 .. 15997 | 0.9% | 2359 | 2884 | 3146 | 37134 | c473e7a49c9a |
| 64 | unoptimized | orientation only | 5 / 5 | 28656 | 28582 .. 28985 | 28625 .. 28867 | 1.4% | 2621 | 3146 | 3408 | 28736 | c473e7a49c9a |
| 128 | unoptimized | orientation only | 5 / 5 | 54973 | 54472 .. 55792 | 54909 .. 54973 | 2.4% | 2621 | 3408 | 3670 | 22947 | c473e7a49c9a |
| 256 | unoptimized | orientation only | 5 / 5 | 94955 | 94771 .. 95328 | 94923 .. 95264 | 0.6% | 2884 | 3670 | 4194 | 20325 | c473e7a49c9a |
| 512 | unoptimized | orientation only | 5 / 5 | 130219 | 129459 .. 130377 | 129836 .. 130223 | 0.7% | 3670 | 5767 | 6291 | 19645 | c473e7a49c9a |
| 1024 | unoptimized | orientation only | 5 / 5 | 143666 | 143154 .. 144111 | 143640 .. 144021 | 0.7% | 6816 | 9437 | 10486 | 19627 | c473e7a49c9a |
| 2048 | unoptimized | orientation only | 5 / 5 | 143293 | 142408 .. 143582 | 143265 .. 143357 | 0.8% | 13631 | 18874 | 18874 | 19827 | c473e7a49c9a |
| 4096 | unoptimized | orientation only | 5 / 5 | 142289 | 141822 .. 142633 | 141966 .. 142347 | 0.6% | 29360 | 33554 | 33554 | 20013 | c473e7a49c9a |

Median, min, max and IQR are of `messages_per_s`. Every column is in `reqresp_outstanding_mtu9000.csv`.

## Comparison with the reference variant

Ratio of the medians of `messages_per_s` against `unoptimized` at the same value. A ratio within the measured noise bound of 1 is printed as "within noise": 6 % for class `reqresp`, or the larger bound of a point that `noise.json` lists as noisier than its class (the column `bound`). The bound was taken: orientation only: AC on, platform_profile performance, governor powersave (intel_pstate active, energy_performance_preference performance, no_turbo 0) on the run's CPUs 2,4,6,8; msgsize_iops and msgsize_bulk at build a1763310baf1, cores_iops and reqresp_cores at 382614a (runner and validation fixes of this stage; the library and the baselines are the same sources).

| value | variant | against | ratio | bound | spread (variant) | spread (reference) | verdict |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | tcp_framed | unoptimized | 85.030 | 6 % | 0.5% | 2.9% | higher (orientation only) |
| 2 | tcp_framed | unoptimized | 60.219 | 6 % | 0.9% | 3.1% | higher (orientation only) |
| 4 | tcp_framed | unoptimized | 38.288 | 6 % | 1.1% | 1.1% | higher (orientation only) |
| 8 | tcp_framed | unoptimized | 23.546 | 6 % | 2.7% | 0.8% | higher (orientation only) |
| 16 | tcp_framed | unoptimized | 13.664 | 6 % | 5.6% | 1.8% | higher (orientation only) |
| 32 | tcp_framed | unoptimized | 8.237 | 6 % | 8.7% | 0.9% | higher (orientation only) |
| 64 | tcp_framed | unoptimized | 5.107 | 6 % | 1.5% | 1.4% | higher (orientation only) |
| 128 | tcp_framed | unoptimized | 2.652 | 6 % | 4.9% | 2.4% | higher (orientation only) |
| 256 | tcp_framed | unoptimized | 1.513 | 6 % | 0.5% | 0.6% | higher (orientation only) |
| 512 | tcp_framed | unoptimized | 1.161 | 6 % | 0.6% | 0.7% | higher (orientation only) |
| 1024 | tcp_framed | unoptimized | 1.087 | 6 % | 0.6% | 0.7% | higher (orientation only) |
| 2048 | tcp_framed | unoptimized | 1.121 | 6 % | 0.2% | 0.8% | higher (orientation only) |
| 1 | udp_mmsg | unoptimized | 88.593 | 6 % | 0.5% | 2.9% | higher (orientation only) |
| 2 | udp_mmsg | unoptimized | 60.843 | 6 % | 1.5% | 3.1% | higher (orientation only) |
| 4 | udp_mmsg | unoptimized | 57.716 | 6 % | 7.1% | 1.1% | higher (orientation only) |
| 8 | udp_mmsg | unoptimized | 36.360 | 6 % | 3.4% | 0.8% | higher (orientation only) |
| 16 | udp_mmsg | unoptimized | 20.462 | 6 % | 2.4% | 1.8% | higher (orientation only) |
| 32 | udp_mmsg | unoptimized | 11.586 | 6 % | 4.3% | 0.9% | higher (orientation only) |
| 64 | udp_mmsg | unoptimized | 6.616 | 6 % | 5.9% | 1.4% | higher (orientation only) |
| 128 | udp_mmsg | unoptimized | 3.467 | 6 % | 1.4% | 2.4% | higher (orientation only) |
| 256 | udp_mmsg | unoptimized | 2.009 | 6 % | 0.8% | 0.6% | higher (orientation only) |
| 512 | udp_mmsg | unoptimized | 1.474 | 6 % | 0.5% | 0.7% | higher (orientation only) |

## Runs not in the numbers

Listed, never hidden, never in a median.

| run | kind | reasons |
| --- | --- | --- |
| tcp_framed.outstanding=4096.r1.a8cdf05761 | excluded | verdict_failed: bounded_memory |
| tcp_framed.outstanding=4096.r2.9982e7e1db | excluded | verdict_failed: bounded_memory |
| tcp_framed.outstanding=4096.r3.be49d3b5e9 | excluded | verdict_failed: bounded_memory |
| tcp_framed.outstanding=4096.r4.ccd689721a | excluded | verdict_failed: bounded_memory |
| tcp_framed.outstanding=4096.r5.83e1e4989c | excluded | verdict_failed: bounded_memory |
| udp_mmsg.outstanding=1024.r1.31e069ba6f | excluded | verdict_failed: unique_delivery, loss_accounting, bounded_memory; collector_missing: req: stability unavailable (t_ms does not increase: no variance is claimed) |
| udp_mmsg.outstanding=1024.r2.f87aabb6f0 | excluded | verdict_failed: unique_delivery, loss_accounting, bounded_memory |
| udp_mmsg.outstanding=1024.r3.4b26fef2e9 | excluded | verdict_failed: unique_delivery, loss_accounting, bounded_memory |
| udp_mmsg.outstanding=1024.r4.3688bbe2e8 | not run | failed: timeout after 70 s (duration, drain and grace): still running: resp |
| udp_mmsg.outstanding=1024.r5.25d47fc9f6 | excluded | verdict_failed: unique_delivery, loss_accounting, bounded_memory; collector_missing: req: stability unavailable (t_ms does not increase: no variance is claimed) |
| udp_mmsg.outstanding=2048.r1.8bbe83a096 | not run | failed: timeout after 70 s (duration, drain and grace): still running: resp |
| udp_mmsg.outstanding=2048.r2.aa8d982628 | not run | failed: timeout after 70 s (duration, drain and grace): still running: resp |
| udp_mmsg.outstanding=2048.r3.b8ef1706ed | not run | failed: timeout after 70 s (duration, drain and grace): still running: resp |
| udp_mmsg.outstanding=2048.r4.77c31786db | not run | failed: timeout after 70 s (duration, drain and grace): still running: resp |
| udp_mmsg.outstanding=2048.r5.efe6d60a9c | not run | failed: timeout after 70 s (duration, drain and grace): still running: resp |
| udp_mmsg.outstanding=4096.r1.04a4d592d0 | not run | failed: timeout after 70 s (duration, drain and grace): still running: resp |
| udp_mmsg.outstanding=4096.r2.be49abc1d6 | not run | failed: timeout after 70 s (duration, drain and grace): still running: resp |
| udp_mmsg.outstanding=4096.r3.ada17c270e | not run | failed: timeout after 70 s (duration, drain and grace): still running: resp |
| udp_mmsg.outstanding=4096.r4.765132f269 | not run | failed: timeout after 70 s (duration, drain and grace): still running: resp |
| udp_mmsg.outstanding=4096.r5.16fd213363 | not run | failed: timeout after 70 s (duration, drain and grace): still running: resp |

## Plots

![reqresp_outstanding_mtu9000 throughput](plots/reqresp_outstanding_mtu9000.throughput.svg)

Source: `plots/reqresp_outstanding_mtu9000.throughput.plot.json`.

![reqresp_outstanding_mtu9000 latency](plots/reqresp_outstanding_mtu9000.latency.svg)

Source: `plots/reqresp_outstanding_mtu9000.latency.plot.json`.

![reqresp_outstanding_mtu9000 cpu](plots/reqresp_outstanding_mtu9000.cpu.svg)

Source: `plots/reqresp_outstanding_mtu9000.cpu.plot.json`.
