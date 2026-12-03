# reqresp_fairness_overload

Class `reqresp`; sweep file `tools/bench/sweeps/reqresp_fairness_overload.toml`; varied parameter `peers`; primary metric `messages_per_s` (msg/s).

Mode: orientation numbers included (`--orientation`). Runs: 40 in the numbers, 0 excluded, 0 not run, 0 damaged.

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
| commit | 76411468b837, 7c9e522b2f33 |
| runs | 40 |

## Points

One row per variant and value: the median of the repeats that count, their smallest and largest, the interquartile range, and the spread by the sweep's own statistic (range / median, limit 15 %). A point with no eligible run has no numbers.

| value | variant | status | runs used / read | median | min .. max | IQR (q1 .. q3) | spread | rtt p50 us | rtt p99 us | rtt p99.9 us | cpu ns per request | commit |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 2 | tcp_framed | orientation only | 5 / 5 | 114210 | 112530 .. 115032 | 114152 .. 114345 | 2.2% | 294.9 | 360.4 | 458.8 | 17002 | 76411468b837 |
| 4 | tcp_framed | orientation only | 5 / 5 | 113860 | 113335 .. 114325 | 113658 .. 114080 | 0.9% | 589.8 | 589.8 | 720.9 | 17767 | 76411468b837 |
| 8 | tcp_framed | orientation only | 5 / 5 | 113250 | 112971 .. 113701 | 113189 .. 113273 | 0.6% | 1180 | 1311 | 1573 | 17977 | 76411468b837 |
| 16 | tcp_framed | orientation only | 5 / 5 | 113932 | 113626 .. 114542 | 113650 .. 114013 | 0.8% | 2359 | 2621 | 3146 | 18795 | 76411468b837 |
| 2 | unoptimized | orientation only | 5 / 5 | 20205 | 20055 .. 20443 | 20119 .. 20271 | 1.9% | 1442 | 2884 | 3146 | 80035 | 7c9e522b2f33 |
| 4 | unoptimized | orientation only | 5 / 5 | 38521 | 38299 .. 38717 | 38500 .. 38613 | 1.1% | 1573 | 3408 | 3670 | 57802 | 7c9e522b2f33 |
| 8 | unoptimized | orientation only | 5 / 5 | 73371 | 73200 .. 73760 | 73203 .. 73679 | 0.8% | 1704 | 3408 | 3670 | 37598 | 7c9e522b2f33 |
| 16 | unoptimized | orientation only | 5 / 5 | 119076 | 118298 .. 119364 | 118572 .. 119318 | 0.9% | 2359 | 4194 | 4719 | 35898 | 7c9e522b2f33 |

Median, min, max and IQR are of `messages_per_s`. Every column is in `reqresp_fairness_overload.csv`.

## Comparison with the reference variant

Ratio of the medians of `messages_per_s` against `unoptimized` at the same value. A ratio within the measured noise bound of 1 is printed as "within noise": 6 % for class `reqresp`, or the larger bound of a point that `noise.json` lists as noisier than its class (the column `bound`). The bound was taken: orientation only: AC on, platform_profile performance, governor powersave (intel_pstate active, energy_performance_preference performance, no_turbo 0) on the run's CPUs 2,4,6,8; msgsize_iops and msgsize_bulk at build a1763310baf1, cores_iops and reqresp_cores at 382614a (runner and validation fixes of this stage; the library and the baselines are the same sources).

| value | variant | against | ratio | bound | spread (variant) | spread (reference) | verdict |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 2 | tcp_framed | unoptimized | 5.652 | 6 % | 2.2% | 1.9% | higher (orientation only) |
| 4 | tcp_framed | unoptimized | 2.956 | 6 % | 0.9% | 1.1% | higher (orientation only) |
| 8 | tcp_framed | unoptimized | 1.544 | 6 % | 0.6% | 0.8% | higher (orientation only) |
| 16 | tcp_framed | unoptimized | 0.957 | 6 % | 0.8% | 0.9% | within noise (orientation only) |

## Runs not in the numbers

None: every run read is in the numbers.

## Plots

![reqresp_fairness_overload throughput](plots/reqresp_fairness_overload.throughput.svg)

Source: `plots/reqresp_fairness_overload.throughput.plot.json`.

![reqresp_fairness_overload latency](plots/reqresp_fairness_overload.latency.svg)

Source: `plots/reqresp_fairness_overload.latency.plot.json`.

![reqresp_fairness_overload cpu](plots/reqresp_fairness_overload.cpu.svg)

Source: `plots/reqresp_fairness_overload.cpu.plot.json`.
