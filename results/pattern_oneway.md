# pattern_oneway

Class `iops`; sweep file `tools/bench/sweeps/pattern_oneway.toml`; varied parameter `pattern`; primary metric `messages_per_s` (msg/s).

Mode: orientation numbers included (`--orientation`). Runs: 10 in the numbers, 0 excluded, 0 not run, 0 damaged.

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
| commit | 5ad1091fd181 |
| runs | 10 |

## Points

One row per variant and value: the median of the repeats that count, their smallest and largest, the interquartile range, and the spread by the sweep's own statistic (range / median, limit 10 %). A point with no eligible run has no numbers.

| value | variant | status | runs used / read | median | min .. max | IQR (q1 .. q3) | spread | rtt p50 us | rtt p99 us | rtt p99.9 us | cpu ns per message | commit |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| bi | unoptimized | orientation only | 5 / 5 | 308035 | 297951 .. 310412 | 303575 .. 308716 | 4.0% | - | - | - | 9467 | 5ad1091fd181 |
| uni | unoptimized | orientation only | 5 / 5 | 255252 | 240576 .. 261569 | 249143 .. 260606 | 8.2% | - | - | - | 8977 | 5ad1091fd181 |

Median, min, max and IQR are of `messages_per_s`. Every column is in `pattern_oneway.csv`.

## Comparison with the reference variant

No variant has numbers beside a reference at the same value.

## Runs not in the numbers

None: every run read is in the numbers.

## Plots

![pattern_oneway throughput](plots/pattern_oneway.throughput.svg)

Source: `plots/pattern_oneway.throughput.plot.json`.

![pattern_oneway cpu](plots/pattern_oneway.cpu.svg)

Source: `plots/pattern_oneway.cpu.plot.json`.
