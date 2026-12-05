# msgsize_bulk

Class `bulk`; sweep file `tools/bench/sweeps/msgsize_bulk.toml`; varied parameter `size`; primary metric `payload_gbytes_per_s` (GB/s).

Mode: orientation numbers included (`--orientation`). Runs: 5 in the numbers, 0 excluded, 0 not run, 0 damaged.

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
| commit | 8f5e0745f915 |
| runs | 5 |

## Points

One row per variant and value: the median of the repeats that count, their smallest and largest, the interquartile range, and the spread by the sweep's own statistic (range / median, limit 10 %). A point with no eligible run has no numbers.

| value | variant | status | runs used / read | median | min .. max | IQR (q1 .. q3) | spread | rtt p50 us | rtt p99 us | rtt p99.9 us | cpu ns per byte | commit |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1MiB | unoptimized | orientation only | 5 / 5 | 0.7695 | 0.7627 .. 0.7737 | 0.7675 .. 0.7723 | 1.4% | - | - | - | 2.837 | 8f5e0745f915 |

Median, min, max and IQR are of `payload_gbytes_per_s`. Every column is in `msgsize_bulk.csv`.

## Comparison with the reference variant

No variant has numbers beside a reference at the same value.

## Runs not in the numbers

None: every run read is in the numbers.

## Plots

![msgsize_bulk throughput](plots/msgsize_bulk.throughput.svg)

Source: `plots/msgsize_bulk.throughput.plot.json`.

![msgsize_bulk cpu](plots/msgsize_bulk.cpu.svg)

Source: `plots/msgsize_bulk.cpu.plot.json`.
