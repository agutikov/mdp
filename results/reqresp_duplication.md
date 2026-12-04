# reqresp_duplication

Class `reqresp`; sweep file `tools/bench/sweeps/reqresp_duplication.toml`; varied parameter `duplication`; primary metric `messages_per_s` (msg/s).

Mode: orientation numbers included (`--orientation`). Runs: 25 in the numbers, 0 excluded, 0 not run, 0 damaged.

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
| commit | 31f4656352b6 |
| runs | 25 |

## Points

One row per variant and value: the median of the repeats that count, their smallest and largest, the interquartile range, and the spread by the sweep's own statistic (range / median, limit 15 %). A point with no eligible run has no numbers.

| value | variant | status | runs used / read | median | min .. max | IQR (q1 .. q3) | spread | rtt p50 us | rtt p99 us | rtt p99.9 us | cpu ns per request | commit |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 0 | unoptimized | orientation only | 5 / 5 | 33031 | 32826 .. 33610 | 32930 .. 33184 | 2.4% | 1704 | 2884 | 3146 | 43173 | 31f4656352b6 |
| 0.1 | unoptimized | orientation only | 5 / 5 | 33458 | 33206 .. 33944 | 33404 .. 33611 | 2.2% | 1573 | 2884 | 3146 | 42532 | 31f4656352b6 |
| 1 | unoptimized | orientation only | 5 / 5 | 33676 | 33155 .. 33829 | 33644 .. 33756 | 2.0% | 1573 | 2884 | 3146 | 42609 | 31f4656352b6 |
| 5 | unoptimized | orientation only | 5 / 5 | 33998 | 33192 .. 34392 | 33593 .. 34388 | 3.5% | 1573 | 2884 | 3146 | 42003 | 31f4656352b6 |
| 10 | unoptimized | orientation only | 5 / 5 | 34174 | 33753 .. 34629 | 33942 .. 34366 | 2.6% | 1573 | 2884 | 3408 | 42029 | 31f4656352b6 |

Median, min, max and IQR are of `messages_per_s`. Every column is in `reqresp_duplication.csv`.

## Comparison with the reference variant

No variant has numbers beside a reference at the same value.

## Runs not in the numbers

None: every run read is in the numbers.

## Plots

![reqresp_duplication throughput](plots/reqresp_duplication.throughput.svg)

Source: `plots/reqresp_duplication.throughput.plot.json`.

![reqresp_duplication latency](plots/reqresp_duplication.latency.svg)

Source: `plots/reqresp_duplication.latency.plot.json`.

![reqresp_duplication cpu](plots/reqresp_duplication.cpu.svg)

Source: `plots/reqresp_duplication.cpu.plot.json`.
