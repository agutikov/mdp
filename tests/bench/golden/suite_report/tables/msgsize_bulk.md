# msgsize_bulk

Class `bulk`; sweep file `tools/bench/sweeps/msgsize_bulk.toml`; varied parameter `size`; primary metric `payload_gbytes_per_s` (GB/s).

Mode: orientation numbers included (`--orientation`). Runs: 15 in the numbers, 0 excluded, 0 not run, 0 damaged.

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
| commit | 0123456789ab, fedcba987654 |
| runs | 15 |

## Points

One row per variant and value: the median of the repeats that count, their smallest and largest, the interquartile range, and the spread by the sweep's own statistic (range / median, limit 10 %). A point with no eligible run has no numbers.

| value | variant | status | runs used / read | median | min .. max | IQR (q1 .. q3) | spread | rtt p50 us | rtt p99 us | rtt p99.9 us | cpu ns per byte | commit |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1MiB | tcp_framed | orientation only | 5 / 5 | 1.857 | 1.85 .. 1.896 | 1.852 .. 1.869 | 2.5% | - | - | - | 0.01137 | 0123456789ab |
| 1MiB | udp_mmsg | orientation only | 5 / 5 | 0.6883 | 0.6806 .. 0.7017 | 0.6877 .. 0.6911 | 3.1% | - | - | - | 0.01134 | 0123456789ab |
| 1MiB | unoptimized | orientation only | 5 / 5 | 0.7773 | 0.7727 .. 0.783 | 0.774 .. 0.7814 | 1.3% | - | - | - | 0.01129 | 0123456789ab, fedcba987654 |

Median, min, max and IQR are of `payload_gbytes_per_s`. Every column is in `msgsize_bulk.csv`.

## Comparison with the reference variant

Ratio of the medians of `payload_gbytes_per_s` against `unoptimized` at the same value. A ratio within the measured noise bound of 1 is printed as "within noise": 4 % for class `bulk`, or the larger bound of a point that `noise.json` lists as noisier than its class (the column `bound`). The bound was taken: orientation only, profile=balanced, governor=powersave.

| value | variant | against | ratio | bound | spread (variant) | spread (reference) | verdict |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 1MiB | tcp_framed | unoptimized | 2.390 | 4 % | 2.5% | 1.3% | higher (orientation only) |
| 1MiB | udp_mmsg | unoptimized | 0.886 | 4 % | 3.1% | 1.3% | lower (orientation only) |

## Runs not in the numbers

None: every run read is in the numbers.

## Plots

![msgsize_bulk throughput](plots/msgsize_bulk.throughput.svg)

Source: `plots/msgsize_bulk.throughput.plot.json`.

![msgsize_bulk cpu](plots/msgsize_bulk.cpu.svg)

Source: `plots/msgsize_bulk.cpu.plot.json`.
