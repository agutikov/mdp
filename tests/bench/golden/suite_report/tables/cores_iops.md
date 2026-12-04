# cores_iops

Class `iops`; sweep file `tools/bench/sweeps/cores_iops.toml`; varied parameter `cores`; primary metric `messages_per_s` (msg/s).

Mode: orientation numbers included (`--orientation`). Runs: 30 in the numbers, 0 excluded, 0 not run, 0 damaged.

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
| runs | 30 |

## Points

One row per variant and value: the median of the repeats that count, their smallest and largest, the interquartile range, and the spread by the sweep's own statistic (range / median, limit 10 %). A point with no eligible run has no numbers.

| value | variant | status | runs used / read | median | min .. max | IQR (q1 .. q3) | spread | rtt p50 us | rtt p99 us | rtt p99.9 us | cpu ns per message | commit |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | tcp_framed | orientation only | 5 / 5 | 295552 | 294707 .. 298691 | 294967 .. 296017 | 1.3% | - | - | - | 11976 | 0123456789ab |
| 4 | tcp_framed | orientation only | 5 / 5 | 601187 | 594682 .. 610986 | 596611 .. 607663 | 2.7% | - | - | - | 12175 | 0123456789ab |
| 1 | udp_mmsg | orientation only | 5 / 5 | 445200 | 441074 .. 451604 | 444172 .. 447647 | 2.4% | - | - | - | 11961 | 0123456789ab |
| 4 | udp_mmsg | orientation only | 5 / 5 | 913482 | 900558 .. 916312 | 906343 .. 914383 | 1.7% | - | - | - | 12091 | 0123456789ab |
| 1 | unoptimized | orientation only | 5 / 5 | 201562 | 199793 .. 203004 | 200639 .. 202720 | 1.6% | - | - | - | 12045 | 0123456789ab |
| 4 | unoptimized | orientation only | 5 / 5 | 398173 | 392361 .. 405151 | 392971 .. 402354 | 3.2% | - | - | - | 12081 | 0123456789ab |

Median, min, max and IQR are of `messages_per_s`. Every column is in `cores_iops.csv`.

## Comparison with the reference variant

Ratio of the medians of `messages_per_s` against `unoptimized` at the same value. A ratio within the measured noise bound of 1 is printed as "within noise": 4 % for class `iops`, or the larger bound of a point that `noise.json` lists as noisier than its class (the column `bound`). The bound was taken: orientation only, profile=balanced, governor=powersave.

| value | variant | against | ratio | bound | spread (variant) | spread (reference) | verdict |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | tcp_framed | unoptimized | 1.466 | 4 % | 1.3% | 1.6% | higher (orientation only) |
| 4 | tcp_framed | unoptimized | 1.510 | 4 % | 2.7% | 3.2% | higher (orientation only) |
| 1 | udp_mmsg | unoptimized | 2.209 | 4 % | 2.4% | 1.6% | higher (orientation only) |
| 4 | udp_mmsg | unoptimized | 2.294 | 4 % | 1.7% | 3.2% | higher (orientation only) |

## Runs not in the numbers

None: every run read is in the numbers.

## Plots

![cores_iops throughput](plots/cores_iops.throughput.svg)

Source: `plots/cores_iops.throughput.plot.json`.

![cores_iops cpu](plots/cores_iops.cpu.svg)

Source: `plots/cores_iops.cpu.plot.json`.
