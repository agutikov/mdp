# msgsize_bulk_8k

Class `bulk`; sweep file `tools/bench/sweeps/msgsize_bulk_8k.toml`; varied parameter `size`; primary metric `payload_gbytes_per_s` (GB/s).

Mode: orientation numbers included (`--orientation`). Runs: 37 in the numbers, 3 excluded, 0 not run, 0 damaged.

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
| runs | 37 |

## Points

One row per variant and value: the median of the repeats that count, their smallest and largest, the interquartile range, and the spread by the sweep's own statistic (range / median, limit 10 %). A point with no eligible run has no numbers.

| value | variant | status | runs used / read | median | min .. max | IQR (q1 .. q3) | spread | rtt p50 us | rtt p99 us | rtt p99.9 us | cpu ns per byte | commit |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1MiB | tcp_framed | orientation only | 2 / 5 | 1.824 | 1.822 .. 1.826 | 1.823 .. 1.825 | 0.2% | - | - | - | 1.044 | c473e7a49c9a |
| 16MiB | tcp_framed | orientation only | 5 / 5 | 1.719 | 1.715 .. 1.726 | 1.716 .. 1.726 | 0.6% | - | - | - | 1.11 | c473e7a49c9a |
| 64MiB | tcp_framed | orientation only | 5 / 5 | 1.677 | 1.673 .. 1.679 | 1.676 .. 1.678 | 0.4% | - | - | - | 1.136 | c473e7a49c9a |
| 256MiB | tcp_framed | orientation only | 5 / 5 | 1.672 | 1.608 .. 1.675 | 1.67 .. 1.672 | 4.0% | - | - | - | 1.14 | c473e7a49c9a |
| 1MiB | unoptimized | orientation only | 5 / 5 | 1.8 | 1.795 .. 1.81 | 1.798 .. 1.802 | 0.8% | - | - | - | 1.438 | c473e7a49c9a |
| 16MiB | unoptimized | orientation only | 5 / 5 | 1.691 | 1.689 .. 1.694 | 1.69 .. 1.693 | 0.3% | - | - | - | 1.52 | c473e7a49c9a |
| 64MiB | unoptimized | orientation only | 5 / 5 | 1.608 | 1.604 .. 1.615 | 1.607 .. 1.614 | 0.7% | - | - | - | 1.564 | c473e7a49c9a |
| 256MiB | unoptimized | orientation only | 5 / 5 | 1.62 | 1.613 .. 1.627 | 1.616 .. 1.621 | 0.9% | - | - | - | 1.55 | c473e7a49c9a |

Median, min, max and IQR are of `payload_gbytes_per_s`. Every column is in `msgsize_bulk_8k.csv`.

## Comparison with the reference variant

Ratio of the medians of `payload_gbytes_per_s` against `unoptimized` at the same value. A ratio within the measured noise bound of 1 is printed as "within noise": 5 % for class `bulk`, or the larger bound of a point that `noise.json` lists as noisier than its class (the column `bound`). The bound was taken: orientation only: AC on, platform_profile performance, governor powersave (intel_pstate active, energy_performance_preference performance, no_turbo 0) on the run's CPUs 2,4,6,8; msgsize_iops and msgsize_bulk at build a1763310baf1, cores_iops and reqresp_cores at 382614a (runner and validation fixes of this stage; the library and the baselines are the same sources).

| value | variant | against | ratio | bound | spread (variant) | spread (reference) | verdict |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 1MiB | tcp_framed | unoptimized | 1.013 | 5 % | 0.2% | 0.8% | within noise (orientation only) |
| 16MiB | tcp_framed | unoptimized | 1.017 | 5 % | 0.6% | 0.3% | within noise (orientation only) |
| 64MiB | tcp_framed | unoptimized | 1.043 | 5 % | 0.4% | 0.7% | within noise (orientation only) |
| 256MiB | tcp_framed | unoptimized | 1.032 | 5 % | 4.0% | 0.9% | within noise (orientation only) |

## Runs not in the numbers

Listed, never hidden, never in a median.

| run | kind | reasons |
| --- | --- | --- |
| tcp_framed.size=1048576.r1.62065074b1 | excluded | collector_missing: resp: stability unavailable (t_ms does not increase: no variance is claimed) |
| tcp_framed.size=1048576.r4.3122305205 | excluded | collector_missing: resp: stability unavailable (t_ms does not increase: no variance is claimed) |
| tcp_framed.size=1048576.r5.767129914a | excluded | collector_missing: resp: stability unavailable (t_ms does not increase: no variance is claimed) |

## Plots

![msgsize_bulk_8k throughput](plots/msgsize_bulk_8k.throughput.svg)

Source: `plots/msgsize_bulk_8k.throughput.plot.json`.

![msgsize_bulk_8k cpu](plots/msgsize_bulk_8k.cpu.svg)

Source: `plots/msgsize_bulk_8k.cpu.plot.json`.
