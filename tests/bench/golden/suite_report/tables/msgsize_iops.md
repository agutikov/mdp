# msgsize_iops

Class `iops`; sweep file `tools/bench/sweeps/msgsize_iops.toml`; varied parameter `size`; primary metric `messages_per_s` (msg/s).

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
| 1KiB | tcp_framed | orientation only | 5 / 5 | 480917 | 471544 .. 483464 | 476432 .. 482667 | 2.5% | - | - | - | 11939 | 0123456789ab |
| 64B | tcp_framed | orientation only | 5 / 5 | 595404 | 591462 .. 611430 | 592337 .. 608603 | 3.4% | - | - | - | 11899 | 0123456789ab |
| 1KiB | udp_mmsg | orientation only | 5 / 5 | 717642 | 706729 .. 733829 | 709977 .. 727620 | 3.8% | - | - | - | 12035 | 0123456789ab |
| 64B | udp_mmsg | orientation only | 5 / 5 | 900907 | 890787 .. 910598 | 898315 .. 908260 | 2.2% | - | - | - | 12036 | 0123456789ab |
| 1KiB | unoptimized | orientation only | 5 / 5 | 319034 | 314494 .. 321631 | 315185 .. 320987 | 2.2% | - | - | - | 11950 | 0123456789ab |
| 64B | unoptimized | orientation only | 5 / 5 | 397181 | 392600 .. 402415 | 392928 .. 400574 | 2.5% | - | - | - | 11936 | 0123456789ab |

Median, min, max and IQR are of `messages_per_s`. Every column is in `msgsize_iops.csv`.

## Comparison with the reference variant

Ratio of the medians of `messages_per_s` against `unoptimized` at the same value. A ratio within the measured noise bound of 1 is printed as "within noise": 4 % for class `iops`, or the larger bound of a point that `noise.json` lists as noisier than its class (the column `bound`). The bound was taken: orientation only, profile=balanced, governor=powersave.

| value | variant | against | ratio | bound | spread (variant) | spread (reference) | verdict |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 1KiB | tcp_framed | unoptimized | 1.507 | 4 % | 2.5% | 2.2% | higher (orientation only) |
| 64B | tcp_framed | unoptimized | 1.499 | 4 % | 3.4% | 2.5% | higher (orientation only) |
| 1KiB | udp_mmsg | unoptimized | 2.249 | 4 % | 3.8% | 2.2% | higher (orientation only) |
| 64B | udp_mmsg | unoptimized | 2.268 | 4 % | 2.2% | 2.5% | higher (orientation only) |

## Runs not in the numbers

None: every run read is in the numbers.

## Plots

![msgsize_iops throughput](plots/msgsize_iops.throughput.svg)

Source: `plots/msgsize_iops.throughput.plot.json`.

![msgsize_iops cpu](plots/msgsize_iops.cpu.svg)

Source: `plots/msgsize_iops.cpu.plot.json`.
