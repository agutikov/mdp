# reqresp_offered_load

Class `reqresp`; sweep file `tools/bench/sweeps/reqresp_offered_load.toml`; varied parameter `offered_load`; primary metric `messages_per_s` (msg/s).

Mode: orientation numbers included (`--orientation`). Runs: 105 in the numbers, 0 excluded, 0 not run, 0 damaged.

> **ORIENTATION ONLY: at least one run in the numbers below was taken off mains power or outside the performance profile, or with the --quick override. These are not results.**

## Environment fingerprint

What the runs in the numbers ran on.

| field | value |
| --- | --- |
| kernel | 7.3.4-3-MANJARO |
| cpu | Intel(R) Core(TM) i9-14900HX, 32 logical |
| governor | powersave x32 |
| power | profile balanced, mains on |
| build | release O3 |
| interfaces | lo mtu 65536 |
| label | orientation only: profile=balanced, ac=True, governor=powersave |
| commit | 7c9e522b2f33 |
| runs | 105 |

## Points

One row per variant and value: the median of the repeats that count, their smallest and largest, the interquartile range, and the spread by the sweep's own statistic (range / median, limit 15 %). A point with no eligible run has no numbers.

| value | variant | status | runs used / read | median | min .. max | IQR (q1 .. q3) | spread | rtt p50 us | rtt p99 us | rtt p99.9 us | cpu ns per request | commit |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 10 | tcp_framed | orientation only | 5 / 5 | 9229 | 9229 .. 9229 | 9229 .. 9229 | 0.0% | 18.43 | 24.57 | 147.5 | 118039 | 7c9e522b2f33 |
| 25 | tcp_framed | orientation only | 5 / 5 | 23419 | 23419 .. 23419 | 23419 .. 23419 | 0.0% | 18.43 | 22.53 | 163.8 | 52249 | 7c9e522b2f33 |
| 50 | tcp_framed | orientation only | 5 / 5 | 45089 | 45089 .. 45089 | 45089 .. 45089 | 0.0% | 18.43 | 22.53 | 163.8 | 31713 | 7c9e522b2f33 |
| 75 | tcp_framed | orientation only | 5 / 5 | 69752 | 69752 .. 69752 | 69752 .. 69752 | 0.0% | 22.53 | 24.57 | 213.0 | 23649 | 7c9e522b2f33 |
| 90 | tcp_framed | orientation only | 5 / 5 | 78358 | 78358 .. 78358 | 78358 .. 78358 | 0.0% | 20.48 | 32.77 | 327.7 | 21667 | 7c9e522b2f33 |
| 100 | tcp_framed | orientation only | 5 / 5 | 93861 | 90420 .. 94246 | 91177 .. 94246 | 4.1% | 106.5 | 589.8 | 852.0 | 17308 | 7c9e522b2f33 |
| overload | tcp_framed | orientation only | 5 / 5 | 92281 | 91812 .. 94846 | 92211 .. 94081 | 3.3% | 426.0 | 786.4 | 852.0 | 15780 | 7c9e522b2f33 |
| 10 | udp_mmsg | orientation only | 5 / 5 | 13040 | 13040 .. 13040 | 13040 .. 13040 | 0.0% | 18.43 | 20.48 | 122.9 | 86641 | 7c9e522b2f33 |
| 25 | udp_mmsg | orientation only | 5 / 5 | 32564 | 32564 .. 32564 | 32564 .. 32564 | 0.0% | 18.43 | 22.53 | 147.5 | 40544 | 7c9e522b2f33 |
| 50 | udp_mmsg | orientation only | 5 / 5 | 63928 | 63928 .. 63928 | 63928 .. 63928 | 0.0% | 22.53 | 24.57 | 131.1 | 25158 | 7c9e522b2f33 |
| 75 | udp_mmsg | orientation only | 5 / 5 | 93278 | 93278 .. 93278 | 93278 .. 93278 | 0.0% | 18.43 | 20.48 | 81.92 | 19304 | 7c9e522b2f33 |
| 90 | udp_mmsg | orientation only | 5 / 5 | 117550 | 117550 .. 117889 | 117550 .. 117571 | 0.3% | 28.67 | 163.8 | 589.8 | 15983 | 7c9e522b2f33 |
| 100 | udp_mmsg | orientation only | 5 / 5 | 130635 | 125116 .. 130700 | 130576 .. 130636 | 4.3% | 229.4 | 458.8 | 524.3 | 14400 | 7c9e522b2f33 |
| overload | udp_mmsg | orientation only | 5 / 5 | 130974 | 128527 .. 131389 | 130781 .. 131180 | 2.2% | 426.0 | 491.5 | 589.8 | 14333 | 7c9e522b2f33 |
| 10 | unoptimized | orientation only | 5 / 5 | 3462 | 3462 .. 3463 | 3462 .. 3463 | 0.0% | 1573 | 2359 | 2359 | 347143 | 7c9e522b2f33 |
| 25 | unoptimized | orientation only | 5 / 5 | 8624 | 8624 .. 8625 | 8624 .. 8624 | 0.0% | 1573 | 2359 | 2621 | 152565 | 7c9e522b2f33 |
| 50 | unoptimized | orientation only | 5 / 5 | 17142 | 17140 .. 17144 | 17140 .. 17143 | 0.0% | 1704 | 2621 | 2621 | 87037 | 7c9e522b2f33 |
| 75 | unoptimized | orientation only | 5 / 5 | 25650 | 25648 .. 25656 | 25649 .. 25654 | 0.0% | 1835 | 2621 | 3146 | 64180 | 7c9e522b2f33 |
| 90 | unoptimized | orientation only | 5 / 5 | 31158 | 31151 .. 31179 | 31152 .. 31163 | 0.1% | 2097 | 2884 | 3408 | 45813 | 7c9e522b2f33 |
| 100 | unoptimized | orientation only | 5 / 5 | 32648 | 32439 .. 32975 | 32476 .. 32799 | 1.6% | 1704 | 2884 | 3670 | 42608 | 7c9e522b2f33 |
| overload | unoptimized | orientation only | 5 / 5 | 32364 | 32101 .. 32739 | 32318 .. 32592 | 2.0% | 1704 | 2884 | 3408 | 42907 | 7c9e522b2f33 |

Median, min, max and IQR are of `messages_per_s`. Every column is in `reqresp_offered_load.csv`.

## Comparison with the reference variant

Ratio of the medians of `messages_per_s` against `unoptimized` at the same value. A ratio within the measured noise bound of 1 is printed as "within noise": 6 % for class `reqresp`, or the larger bound of a point that `noise.json` lists as noisier than its class (the column `bound`). The bound was taken: orientation only: AC on, platform_profile performance, governor powersave (intel_pstate active, energy_performance_preference performance, no_turbo 0) on the run's CPUs 2,4,6,8; msgsize_iops and msgsize_bulk at build a1763310baf1, cores_iops and reqresp_cores at 382614a (runner and validation fixes of this stage; the library and the baselines are the same sources).

| value | variant | against | ratio | bound | spread (variant) | spread (reference) | verdict |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 10 | tcp_framed | unoptimized | 2.665 | 6 % | 0.0% | 0.0% | higher (orientation only) |
| 25 | tcp_framed | unoptimized | 2.715 | 6 % | 0.0% | 0.0% | higher (orientation only) |
| 50 | tcp_framed | unoptimized | 2.630 | 6 % | 0.0% | 0.0% | higher (orientation only) |
| 75 | tcp_framed | unoptimized | 2.719 | 6 % | 0.0% | 0.0% | higher (orientation only) |
| 90 | tcp_framed | unoptimized | 2.515 | 6 % | 0.0% | 0.1% | higher (orientation only) |
| 100 | tcp_framed | unoptimized | 2.875 | 6 % | 4.1% | 1.6% | higher (orientation only) |
| overload | tcp_framed | unoptimized | 2.851 | 6 % | 3.3% | 2.0% | higher (orientation only) |
| 10 | udp_mmsg | unoptimized | 3.766 | 6 % | 0.0% | 0.0% | higher (orientation only) |
| 25 | udp_mmsg | unoptimized | 3.776 | 6 % | 0.0% | 0.0% | higher (orientation only) |
| 50 | udp_mmsg | unoptimized | 3.729 | 6 % | 0.0% | 0.0% | higher (orientation only) |
| 75 | udp_mmsg | unoptimized | 3.637 | 6 % | 0.0% | 0.0% | higher (orientation only) |
| 90 | udp_mmsg | unoptimized | 3.773 | 6 % | 0.3% | 0.1% | higher (orientation only) |
| 100 | udp_mmsg | unoptimized | 4.001 | 6 % | 4.3% | 1.6% | higher (orientation only) |
| overload | udp_mmsg | unoptimized | 4.047 | 6 % | 2.2% | 2.0% | higher (orientation only) |

## Runs not in the numbers

None: every run read is in the numbers.

## Plots

![reqresp_offered_load throughput](plots/reqresp_offered_load.throughput.svg)

Source: `plots/reqresp_offered_load.throughput.plot.json`.

![reqresp_offered_load latency](plots/reqresp_offered_load.latency.svg)

Source: `plots/reqresp_offered_load.latency.plot.json`.

![reqresp_offered_load cpu](plots/reqresp_offered_load.cpu.svg)

Source: `plots/reqresp_offered_load.cpu.plot.json`.
