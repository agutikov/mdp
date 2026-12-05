# msgsize_iops

Class `iops`; sweep file `tools/bench/sweeps/msgsize_iops.toml`; varied parameter `size`; primary metric `messages_per_s` (msg/s).

Mode: orientation numbers included (`--orientation`). Runs: 10 in the numbers, 0 excluded, 0 not run, 0 damaged.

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
| runs | 10 |

## Points

One row per variant and value: the median of the repeats that count, their smallest and largest, the interquartile range, and the spread by the sweep's own statistic (range / median, limit 10 %). A point with no eligible run has no numbers.

| value | variant | status | runs used / read | median | min .. max | IQR (q1 .. q3) | spread | rtt p50 us | rtt p99 us | rtt p99.9 us | cpu ns per message | commit |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 64B | unoptimized | orientation only | 5 / 5 | 416707 | 411648 .. 420413 | 412674 .. 418551 | 2.1% | - | - | - | 5008 | 8f5e0745f915 |
| 1KiB | unoptimized | orientation only | 5 / 5 | 340466 | 331007 .. 345409 | 339684 .. 342948 | 4.2% | - | - | - | 6552 | 8f5e0745f915 |

Median, min, max and IQR are of `messages_per_s`. Every column is in `msgsize_iops.csv`.

## Comparison with the reference variant

No variant has numbers beside a reference at the same value.

## Runs not in the numbers

None: every run read is in the numbers.

## Plots

![msgsize_iops throughput](plots/msgsize_iops.throughput.svg)

Source: `plots/msgsize_iops.throughput.plot.json`.

![msgsize_iops cpu](plots/msgsize_iops.cpu.svg)

Source: `plots/msgsize_iops.cpu.plot.json`.
