# reqresp_outstanding_mtu9000

Class `reqresp`; sweep file `tools/bench/sweeps/reqresp_outstanding_mtu9000.toml`; varied parameter `outstanding`; primary metric `messages_per_s` (msg/s).

Mode: orientation numbers included (`--orientation`). Runs: 59 in the numbers, 2 excluded, 0 not run, 0 damaged.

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
| runs | 59 |

## Points

One row per variant and value: the median of the repeats that count, their smallest and largest, the interquartile range, and the spread by the sweep's own statistic (range / median, limit 10 %). A point with no eligible run has no numbers.

| value | variant | status | runs used / read | median | min .. max | IQR (q1 .. q3) | spread | rtt p50 us | rtt p99 us | rtt p99.9 us | cpu ns per request | commit |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | tcp_framed | orientation only | 5 / 5 | 13635 | 13342 .. 13716 | 13380 .. 13649 | 2.7% | 1173 | 1878 | 2464 | 15600 | 0123456789ab |
| 16 | tcp_framed | orientation only | 6 / 6 | 69239 | 54787 .. 83200 | 55396 .. 83130 | 41.0% | 240.5 | 384.8 | 505.0 | 15600 | 0123456789ab |
| 64 | tcp_framed | orientation only | 5 / 5 | 86734 | 85532 .. 88225 | 85812 .. 86740 | 3.1% | 184.5 | 295.2 | 387.4 | 15600 | 0123456789ab |
| 256 | tcp_framed | orientation only | 5 / 5 | 94012 | 91033 .. 94600 | 92672 .. 94444 | 3.8% | 170.2 | 272.3 | 357.4 | 15600 | 0123456789ab |
| 1 | udp_mmsg | orientation only | 5 / 5 | 14415 | 14277 .. 14715 | 14311 .. 14702 | 3.0% | 1110 | 1776 | 2331 | 14800 | 0123456789ab |
| 16 | udp_mmsg | orientation only | 5 / 5 | 86750 | 85425 .. 88236 | 85664 .. 86949 | 3.2% | 184.4 | 295.1 | 387.3 | 14800 | 0123456789ab |
| 64 | udp_mmsg | orientation only | 4 / 5 | 116316 | 113857 .. 117344 | 115161 .. 117113 | 3.0% | 137.6 | 220.1 | 288.9 | 14800 | 0123456789ab |
| 256 | udp_mmsg | orientation only | 5 / 5 | 124706 | 123557 .. 128066 | 123665 .. 125991 | 3.6% | 128.3 | 205.3 | 269.4 | 14800 | 0123456789ab |
| 1 | unoptimized | orientation only | 5 / 5 | 2623 | 2571 .. 2654 | 2622 .. 2649 | 3.2% | 6099 | 9759 | 12808 | 36000 | 0123456789ab |
| 16 | unoptimized | orientation only | 4 / 5 | 33815 | 33350 .. 34003 | 33636 .. 33925 | 1.9% | 473.2 | 757.1 | 993.6 | 36000 | 0123456789ab |
| 64 | unoptimized | orientation only | 5 / 5 | 81806 | 81175 .. 83373 | 81607 .. 83338 | 2.7% | 195.6 | 312.9 | 410.7 | 36000 | 0123456789ab |
| 256 | unoptimized | orientation only | 5 / 5 | 129589 | 129011 .. 132087 | 129511 .. 130573 | 2.4% | 123.5 | 197.5 | 259.3 | 36000 | 0123456789ab |

Median, min, max and IQR are of `messages_per_s`. Every column is in `reqresp_outstanding_mtu9000.csv`.

## Comparison with the reference variant

Ratio of the medians of `messages_per_s` against `unoptimized` at the same value. A ratio within the measured noise bound of 1 is printed as "within noise": 4 % for class `reqresp`, or the larger bound of a point that `noise.json` lists as noisier than its class (the column `bound`). The bound was taken: orientation only, profile=balanced, governor=powersave.

| value | variant | against | ratio | bound | spread (variant) | spread (reference) | verdict |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | tcp_framed | unoptimized | 5.198 | 4 % | 2.7% | 3.2% | higher (orientation only) |
| 16 | tcp_framed | unoptimized | 2.048 | 4 % | 41.0% | 1.9% | higher (orientation only) |
| 64 | tcp_framed | unoptimized | 1.060 | 4 % | 3.1% | 2.7% | higher (orientation only) |
| 256 | tcp_framed | unoptimized | 0.725 | 4 % | 3.8% | 2.4% | lower (orientation only) |
| 1 | udp_mmsg | unoptimized | 5.495 | 4 % | 3.0% | 3.2% | higher (orientation only) |
| 16 | udp_mmsg | unoptimized | 2.565 | 4 % | 3.2% | 1.9% | higher (orientation only) |
| 64 | udp_mmsg | unoptimized | 1.422 | 4 % | 3.0% | 2.7% | higher (orientation only) |
| 256 | udp_mmsg | unoptimized | 0.962 | 4 % | 3.6% | 2.4% | within noise (orientation only) |

## Runs not in the numbers

Listed, never hidden, never in a median.

| run | kind | reasons |
| --- | --- | --- |
| udp_mmsg.outstanding=64.r5.cfde32886c | excluded | dirty_tree: tracked files differ from commit 0123456789ab |
| unoptimized.outstanding=16.r3.dc4f75958a | excluded | verdict_failed: integrity |

## Plots

![reqresp_outstanding_mtu9000 throughput](plots/reqresp_outstanding_mtu9000.throughput.svg)

Source: `plots/reqresp_outstanding_mtu9000.throughput.plot.json`.

![reqresp_outstanding_mtu9000 latency](plots/reqresp_outstanding_mtu9000.latency.svg)

Source: `plots/reqresp_outstanding_mtu9000.latency.plot.json`.

![reqresp_outstanding_mtu9000 cpu](plots/reqresp_outstanding_mtu9000.cpu.svg)

Source: `plots/reqresp_outstanding_mtu9000.cpu.plot.json`.
