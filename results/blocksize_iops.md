# blocksize_iops

Class `iops`; sweep file `tools/bench/sweeps/blocksize_iops.toml`; varied parameter `block_size`; primary metric `messages_per_s` (msg/s).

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

| value | variant | status | runs used / read | median | min .. max | IQR (q1 .. q3) | spread | rtt p50 us | rtt p99 us | rtt p99.9 us | cpu ns per message | commit |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1KiB | unoptimized | orientation only | 5 / 5 | 341028 | 339416 .. 342336 | 340631 .. 341679 | 0.9% | - | - | - | 6617 | 975e2ede86c4 |
| 4KiB | unoptimized | orientation only | 5 / 5 | 337495 | 326920 .. 343052 | 333371 .. 342154 | 4.8% | - | - | - | 6372 | 975e2ede86c4 |
| 8KiB | unoptimized | orientation only | 5 / 5 | 343498 | 342171 .. 343945 | 343267 .. 343500 | 0.5% | - | - | - | 6295 | 975e2ede86c4 |

Median, min, max and IQR are of `messages_per_s`. Every column is in `blocksize_iops.csv`.

## Comparison with the reference variant

No variant has numbers beside a reference at the same value.

## Runs not in the numbers

None: every run read is in the numbers.

## Plots

![blocksize_iops throughput](plots/blocksize_iops.throughput.svg)

Source: `plots/blocksize_iops.throughput.plot.json`.

![blocksize_iops cpu](plots/blocksize_iops.cpu.svg)

Source: `plots/blocksize_iops.cpu.plot.json`.
