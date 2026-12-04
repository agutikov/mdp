# reqresp_topology

Class `reqresp`; sweep file `tools/bench/sweeps/reqresp_topology.toml`; varied parameter `topology`; primary metric `messages_per_s` (msg/s).

Mode: orientation numbers included (`--orientation`). Runs: 29 in the numbers, 1 excluded, 0 not run, 0 damaged.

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
| commit | 484319daabbc |
| runs | 29 |

## Points

One row per variant and value: the median of the repeats that count, their smallest and largest, the interquartile range, and the spread by the sweep's own statistic (range / median, limit 15 %). A point with no eligible run has no numbers.

| value | variant | status | runs used / read | median | min .. max | IQR (q1 .. q3) | spread | rtt p50 us | rtt p99 us | rtt p99.9 us | cpu ns per request | commit |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1:1 | tcp_framed | orientation only | 4 / 5 | 88159 | 87148 .. 90440 | 87533 .. 89103 | 3.7% | 114.7 | 229.4 | 327.7 | 16293 | 484319daabbc |
| N:1 | tcp_framed | orientation only | 5 / 5 | 114026 | 113308 .. 114212 | 113613 .. 114111 | 0.8% | 589.8 | 655.4 | 786.4 | 17776 | 484319daabbc |
| 1:1 | unoptimized | orientation only | 5 / 5 | 10434 | 9997 .. 10515 | 10295 .. 10451 | 5.0% | 1311 | 2621 | 2884 | 78858 | 484319daabbc |
| 1:N | unoptimized | orientation only | 5 / 5 | 12476 | 12448 .. 12566 | 12454 .. 12542 | 0.9% | 1180 | 2359 | 2621 | 99638 | 484319daabbc |
| N:1 | unoptimized | orientation only | 5 / 5 | 40388 | 39958 .. 40657 | 40050 .. 40412 | 1.7% | 1442 | 3146 | 3670 | 49639 | 484319daabbc |
| N:N | unoptimized | orientation only | 5 / 5 | 48233 | 47883 .. 48587 | 48200 .. 48251 | 1.5% | 1311 | 2621 | 2884 | 53173 | 484319daabbc |

Median, min, max and IQR are of `messages_per_s`. Every column is in `reqresp_topology.csv`.

## Comparison with the reference variant

Ratio of the medians of `messages_per_s` against `unoptimized` at the same value. A ratio within the measured noise bound of 1 is printed as "within noise": 6 % for class `reqresp`, or the larger bound of a point that `noise.json` lists as noisier than its class (the column `bound`). The bound was taken: orientation only: AC on, platform_profile performance, governor powersave (intel_pstate active, energy_performance_preference performance, no_turbo 0) on the run's CPUs 2,4,6,8; msgsize_iops and msgsize_bulk at build a1763310baf1, cores_iops and reqresp_cores at 382614a (runner and validation fixes of this stage; the library and the baselines are the same sources).

| value | variant | against | ratio | bound | spread (variant) | spread (reference) | verdict |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 1:1 | tcp_framed | unoptimized | 8.449 | 6 % | 3.7% | 5.0% | higher (orientation only) |
| N:1 | tcp_framed | unoptimized | 2.823 | 6 % | 0.8% | 1.7% | higher (orientation only) |

## Runs not in the numbers

Listed, never hidden, never in a median.

| run | kind | reasons |
| --- | --- | --- |
| tcp_framed.topology=1_1.r5.e125d71b44 | excluded | collector_missing: resp: stability unavailable (t_ms does not increase: no variance is claimed) |

## Plots

![reqresp_topology throughput](plots/reqresp_topology.throughput.svg)

Source: `plots/reqresp_topology.throughput.plot.json`.

![reqresp_topology latency](plots/reqresp_topology.latency.svg)

Source: `plots/reqresp_topology.latency.plot.json`.

![reqresp_topology cpu](plots/reqresp_topology.cpu.svg)

Source: `plots/reqresp_topology.cpu.plot.json`.
