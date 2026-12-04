# reqresp_hold_message

Class `reqresp`; sweep file `tools/bench/sweeps/reqresp_hold_message.toml`; varied parameter `hold`; primary metric `messages_per_s` (msg/s).

Mode: orientation numbers included (`--orientation`). Runs: 20 in the numbers, 0 excluded, 0 not run, 0 damaged.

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
| commit | 8996c066b62e |
| runs | 20 |

## Points

One row per variant and value: the median of the repeats that count, their smallest and largest, the interquartile range, and the spread by the sweep's own statistic (range / median, limit 25 %). A point with no eligible run has no numbers.

| value | variant | status | runs used / read | median | min .. max | IQR (q1 .. q3) | spread | rtt p50 us | rtt p99 us | rtt p99.9 us | cpu ns per request | commit |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 0 | unoptimized | orientation only | 5 / 5 | 11003 | 10950 .. 11139 | 10994 .. 11078 | 1.7% | 1311 | 2621 | 2884 | 84713 | 8996c066b62e |
| 1 | unoptimized | orientation only | 5 / 5 | 10966 | 10914 .. 10991 | 10933 .. 10970 | 0.7% | 1311 | 2621 | 2884 | 85993 | 8996c066b62e |
| 5 | unoptimized | orientation only | 5 / 5 | 10582 | 10529 .. 10594 | 10556 .. 10591 | 0.6% | 1311 | 2621 | 2884 | 88113 | 8996c066b62e |
| 10 | unoptimized | orientation only | 5 / 5 | 8440 | 8410 .. 8464 | 8417 .. 8449 | 0.6% | 1311 | 2621 | 2884 | 90052 | 8996c066b62e |

Median, min, max and IQR are of `messages_per_s`. Every column is in `reqresp_hold_message.csv`.

## Comparison with the reference variant

No variant has numbers beside a reference at the same value.

## Runs not in the numbers

None: every run read is in the numbers.

## Plots

![reqresp_hold_message throughput](plots/reqresp_hold_message.throughput.svg)

Source: `plots/reqresp_hold_message.throughput.plot.json`.

![reqresp_hold_message latency](plots/reqresp_hold_message.latency.svg)

Source: `plots/reqresp_hold_message.latency.plot.json`.

![reqresp_hold_message cpu](plots/reqresp_hold_message.cpu.svg)

Source: `plots/reqresp_hold_message.cpu.plot.json`.
