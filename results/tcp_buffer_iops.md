# tcp_buffer_iops

Class `iops`; sweep file `tools/bench/sweeps/tcp_buffer_iops.toml`; varied parameter `tcp_buffer`; primary metric `messages_per_s` (msg/s).

Mode: orientation numbers included (`--orientation`). Runs: 25 in the numbers, 0 excluded, 0 not run, 0 damaged.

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
| commit | 9ce03a2ba656 |
| runs | 25 |

## Points

One row per variant and value: the median of the repeats that count, their smallest and largest, the interquartile range, and the spread by the sweep's own statistic (range / median, limit 10 %). A point with no eligible run has no numbers.

| value | variant | status | runs used / read | median | min .. max | IQR (q1 .. q3) | spread | rtt p50 us | rtt p99 us | rtt p99.9 us | cpu ns per message | commit |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 64B | tcp_framed | orientation only | 5 / 5 | 345552 | 344925 .. 347533 | 345038 .. 347055 | 0.8% | - | - | - | 3725 | 9ce03a2ba656 |
| 512B | tcp_framed | orientation only | 5 / 5 | 1137338 | 487531 .. 1155349 | 1134989 .. 1148186 | 58.7% | - | - | - | 1657 | 9ce03a2ba656 |
| 4KiB | tcp_framed | orientation only | 5 / 5 | 474187 | 465081 .. 484809 | 472901 .. 484264 | 4.2% | - | - | - | 3118 | 9ce03a2ba656 |
| 32KiB | tcp_framed | orientation only | 5 / 5 | 483890 | 478936 .. 487592 | 480728 .. 485098 | 1.8% | - | - | - | 3111 | 9ce03a2ba656 |
| 128KiB | tcp_framed | orientation only | 5 / 5 | 484266 | 481669 .. 490133 | 483032 .. 486687 | 1.7% | - | - | - | 3118 | 9ce03a2ba656 |

Median, min, max and IQR are of `messages_per_s`. Every column is in `tcp_buffer_iops.csv`.

## Comparison with the reference variant

No variant has numbers beside a reference at the same value.

## Runs not in the numbers

None: every run read is in the numbers.

## Plots

![tcp_buffer_iops throughput](plots/tcp_buffer_iops.throughput.svg)

Source: `plots/tcp_buffer_iops.throughput.plot.json`.

![tcp_buffer_iops cpu](plots/tcp_buffer_iops.cpu.svg)

Source: `plots/tcp_buffer_iops.cpu.plot.json`.
