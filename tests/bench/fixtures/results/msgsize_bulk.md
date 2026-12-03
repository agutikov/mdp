# msgsize_bulk

Class `bulk`; sweep file `tools/bench/sweeps/msgsize_bulk.toml`; varied parameter `size`; primary metric `payload_gbytes_per_s` (GB/s).

Mode: orientation numbers included (`--orientation`). Runs: 12 in the numbers, 0 excluded, 0 not run, 0 damaged.

> **ORIENTATION ONLY: at least one run in the numbers below was taken off mains power or outside the performance profile, or with the --quick override. These are not results.**

## Environment fingerprint

What the runs in the numbers ran on.

| field | value |
| --- | --- |
| kernel | 6.0.0-fixture |
| cpu | Synthetic CPU, 8 logical |
| governor | powersave x8 |
| power | profile balanced, mains on |
| build | release O3 |
| interfaces | lo mtu 65536 |
| label | orientation only: profile=balanced, ac=True, governor=powersave |
| commit | 0123456789ab |
| runs | 12 |

## Points

One row per variant and value: the median of the repeats that count, their smallest and largest, the interquartile range, and the spread by the sweep's own statistic (range / median, limit 10 %). A point with no eligible run has no numbers.

| value | variant | status | runs used / read | median | min .. max | IQR (q1 .. q3) | spread | rtt p50 us | rtt p99 us | rtt p99.9 us | cpu ns per byte | commit |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1MiB | tcp_framed | orientation only | 3 / 3 | 2.424 | 2.304 .. 2.455 | 2.364 .. 2.439 | 6.2% | - | - | - | 0.4592 | 0123456789ab |
| 4MiB | tcp_framed | orientation only | 3 / 3 | 2.669 | 2.649 .. 2.889 | 2.659 .. 2.779 | 9.0% | - | - | - | 0.1163 | 0123456789ab |
| 1MiB | unoptimized | orientation only | 3 / 3 | 1.126 | 1.08 .. 1.143 | 1.103 .. 1.135 | 5.5% | - | - | - | 0.4466 | 0123456789ab |
| 4MiB | unoptimized | orientation only | 3 / 3 | 1.239 | 1.231 .. 1.286 | 1.235 .. 1.263 | 4.5% | - | - | - | 0.1129 | 0123456789ab |

Median, min, max and IQR are of `payload_gbytes_per_s`. Every column is in `msgsize_bulk.csv`.

## Comparison with the reference variant

Ratio of the medians of `payload_gbytes_per_s` against `unoptimized` at the same value. A ratio within the measured noise bound of 1 is printed as "within noise": 6 % for class `bulk`, or the larger bound of a point that `noise.json` lists as noisier than its class (the column `bound`). The bound was taken: synthetic fixture: not a measurement.

| value | variant | against | ratio | bound | spread (variant) | spread (reference) | verdict |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 1MiB | tcp_framed | unoptimized | 2.152 | 6 % | 6.2% | 5.5% | higher (orientation only) |
| 4MiB | tcp_framed | unoptimized | 2.154 | 6 % | 9.0% | 4.5% | higher (orientation only) |

## Runs not in the numbers

None: every run read is in the numbers.

## Plots

![msgsize_bulk throughput](plots/msgsize_bulk.throughput.svg)

Source: `plots/msgsize_bulk.throughput.plot.json`.

![msgsize_bulk cpu](plots/msgsize_bulk.cpu.svg)

Source: `plots/msgsize_bulk.cpu.plot.json`.
