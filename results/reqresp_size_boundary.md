# reqresp_size_boundary

Class `reqresp`; sweep file `tools/bench/sweeps/reqresp_size_boundary.toml`; varied parameter `size`; primary metric `messages_per_s` (msg/s).

Mode: orientation numbers included (`--orientation`). Runs: 19 in the numbers, 1 excluded, 0 not run, 0 damaged.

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
| runs | 19 |

## Points

One row per variant and value: the median of the repeats that count, their smallest and largest, the interquartile range, and the spread by the sweep's own statistic (range / median, limit 10 %). A point with no eligible run has no numbers.

| value | variant | status | runs used / read | median | min .. max | IQR (q1 .. q3) | spread | rtt p50 us | rtt p99 us | rtt p99.9 us | cpu ns per request | commit |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 4KiB | tcp_framed | orientation only | 4 / 5 | 138621 | 136687 .. 145028 | 137342 .. 141018 | 6.0% | 278.5 | 589.8 | 655.4 | 10752 | c473e7a49c9a |
| 4160B | tcp_framed | orientation only | 5 / 5 | 138315 | 137325 .. 142470 | 138052 .. 139567 | 3.7% | 294.9 | 589.8 | 655.4 | 10892 | c473e7a49c9a |
| 4KiB | unoptimized | orientation only | 5 / 5 | 28759 | 28423 .. 28801 | 28739 .. 28786 | 1.3% | 2621 | 2884 | 3408 | 27921 | c473e7a49c9a |
| 4160B | unoptimized | orientation only | 5 / 5 | 30165 | 29427 .. 30427 | 30013 .. 30405 | 3.3% | 2621 | 3146 | 3408 | 31712 | c473e7a49c9a |

Median, min, max and IQR are of `messages_per_s`. Every column is in `reqresp_size_boundary.csv`.

## Comparison with the reference variant

Ratio of the medians of `messages_per_s` against `unoptimized` at the same value. A ratio within the measured noise bound of 1 is printed as "within noise": 6 % for class `reqresp`, or the larger bound of a point that `noise.json` lists as noisier than its class (the column `bound`). The bound was taken: orientation only: AC on, platform_profile performance, governor powersave (intel_pstate active, energy_performance_preference performance, no_turbo 0) on the run's CPUs 2,4,6,8; msgsize_iops and msgsize_bulk at build a1763310baf1, cores_iops and reqresp_cores at 382614a (runner and validation fixes of this stage; the library and the baselines are the same sources).

| value | variant | against | ratio | bound | spread (variant) | spread (reference) | verdict |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 4KiB | tcp_framed | unoptimized | 4.820 | 6 % | 6.0% | 1.3% | higher (orientation only) |
| 4160B | tcp_framed | unoptimized | 4.585 | 6 % | 3.7% | 3.3% | higher (orientation only) |

## Runs not in the numbers

Listed, never hidden, never in a median.

| run | kind | reasons |
| --- | --- | --- |
| tcp_framed.size=4096.r4.aa501d58d2 | excluded | collector_missing: resp: stability unavailable (t_ms does not increase: no variance is claimed) |

## Plots

![reqresp_size_boundary throughput](plots/reqresp_size_boundary.throughput.svg)

Source: `plots/reqresp_size_boundary.throughput.plot.json`.

![reqresp_size_boundary latency](plots/reqresp_size_boundary.latency.svg)

Source: `plots/reqresp_size_boundary.latency.plot.json`.

![reqresp_size_boundary cpu](plots/reqresp_size_boundary.cpu.svg)

Source: `plots/reqresp_size_boundary.cpu.plot.json`.
