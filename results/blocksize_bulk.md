# blocksize_bulk

Class `bulk`; sweep file `tools/bench/sweeps/blocksize_bulk.toml`; varied parameter `block_size`; primary metric `payload_gbytes_per_s` (GB/s).

Mode: orientation numbers included (`--orientation`). Runs: 15 in the numbers, 0 excluded, 0 not run, 0 damaged.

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
| commit | 975e2ede86c4 |
| runs | 15 |

## Points

One row per variant and value: the median of the repeats that count, their smallest and largest, the interquartile range, and the spread by the sweep's own statistic (range / median, limit 10 %). A point with no eligible run has no numbers.

| value | variant | status | runs used / read | median | min .. max | IQR (q1 .. q3) | spread | rtt p50 us | rtt p99 us | rtt p99.9 us | cpu ns per byte | commit |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1KiB | unoptimized | orientation only | 5 / 5 | 0.7572 | 0.7511 .. 0.76 | 0.7547 .. 0.7595 | 1.2% | - | - | - | 2.843 | 975e2ede86c4 |
| 4KiB | unoptimized | orientation only | 5 / 5 | 1.795 | 1.775 .. 1.8 | 1.788 .. 1.799 | 1.4% | - | - | - | 1.611 | 975e2ede86c4 |
| 8KiB | unoptimized | orientation only | 5 / 5 | 1.81 | 1.801 .. 1.828 | 1.802 .. 1.811 | 1.5% | - | - | - | 1.435 | 975e2ede86c4 |

Median, min, max and IQR are of `payload_gbytes_per_s`. Every column is in `blocksize_bulk.csv`.

## Comparison with the reference variant

No variant has numbers beside a reference at the same value.

## Runs not in the numbers

None: every run read is in the numbers.

## Plots

![blocksize_bulk throughput](plots/blocksize_bulk.throughput.svg)

Source: `plots/blocksize_bulk.throughput.plot.json`.

![blocksize_bulk cpu](plots/blocksize_bulk.cpu.svg)

Source: `plots/blocksize_bulk.cpu.plot.json`.
