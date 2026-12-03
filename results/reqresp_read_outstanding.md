# reqresp_read_outstanding

Class `reqresp`; sweep file `tools/bench/sweeps/reqresp_read_outstanding.toml`; varied parameter `outstanding`; primary metric `messages_per_s` (msg/s).

Mode: orientation numbers included (`--orientation`). Runs: 65 in the numbers, 0 excluded, 0 not run, 0 damaged.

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
| commit | c473e7a49c9a |
| runs | 65 |

## Points

One row per variant and value: the median of the repeats that count, their smallest and largest, the interquartile range, and the spread by the sweep's own statistic (range / median, limit 10 %). A point with no eligible run has no numbers.

| value | variant | status | runs used / read | median | min .. max | IQR (q1 .. q3) | spread | rtt p50 us | rtt p99 us | rtt p99.9 us | cpu ns per request | commit |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | unoptimized | orientation only | 5 / 5 | 785.7 | 772.4 .. 793.6 | 781.6 .. 786.2 | 2.7% | 1180 | 2359 | 2359 | 206173 | c473e7a49c9a |
| 2 | unoptimized | orientation only | 5 / 5 | 1547 | 1524 .. 1565 | 1545 .. 1551 | 2.6% | 1180 | 2359 | 2359 | 131532 | c473e7a49c9a |
| 4 | unoptimized | orientation only | 5 / 5 | 2939 | 2893 .. 2989 | 2928 .. 2964 | 3.3% | 1180 | 2359 | 2621 | 92598 | c473e7a49c9a |
| 8 | unoptimized | orientation only | 5 / 5 | 5321 | 5294 .. 5369 | 5317 .. 5351 | 1.4% | 1180 | 2621 | 2621 | 66219 | c473e7a49c9a |
| 16 | unoptimized | orientation only | 5 / 5 | 9310 | 9298 .. 9566 | 9298 .. 9376 | 2.9% | 1442 | 2884 | 2884 | 44732 | c473e7a49c9a |
| 32 | unoptimized | orientation only | 5 / 5 | 17603 | 17497 .. 17686 | 17571 .. 17607 | 1.1% | 2359 | 2884 | 3146 | 30882 | c473e7a49c9a |
| 64 | unoptimized | orientation only | 5 / 5 | 32736 | 31980 .. 33068 | 32461 .. 32821 | 3.3% | 2359 | 3146 | 3408 | 23560 | c473e7a49c9a |
| 128 | unoptimized | orientation only | 5 / 5 | 63635 | 62897 .. 64017 | 63157 .. 63803 | 1.8% | 1704 | 3146 | 3670 | 18634 | c473e7a49c9a |
| 256 | unoptimized | orientation only | 5 / 5 | 103016 | 102696 .. 103180 | 102926 .. 103029 | 0.5% | 2884 | 3408 | 3932 | 16540 | c473e7a49c9a |
| 512 | unoptimized | orientation only | 5 / 5 | 148502 | 148147 .. 149398 | 148288 .. 149010 | 0.8% | 3408 | 5243 | 5767 | 15572 | c473e7a49c9a |
| 1024 | unoptimized | orientation only | 5 / 5 | 179555 | 178071 .. 179819 | 178582 .. 179795 | 1.0% | 5767 | 7864 | 9437 | 15201 | c473e7a49c9a |
| 2048 | unoptimized | orientation only | 5 / 5 | 182432 | 180768 .. 182953 | 182065 .. 182684 | 1.2% | 11534 | 14680 | 18874 | 15188 | c473e7a49c9a |
| 4096 | unoptimized | orientation only | 5 / 5 | 181338 | 179558 .. 182081 | 181050 .. 181665 | 1.4% | 23069 | 27263 | 29360 | 15320 | c473e7a49c9a |

Median, min, max and IQR are of `messages_per_s`. Every column is in `reqresp_read_outstanding.csv`.

## Comparison with the reference variant

No variant has numbers beside a reference at the same value.

## Runs not in the numbers

None: every run read is in the numbers.

## Plots

![reqresp_read_outstanding throughput](plots/reqresp_read_outstanding.throughput.svg)

Source: `plots/reqresp_read_outstanding.throughput.plot.json`.

![reqresp_read_outstanding latency](plots/reqresp_read_outstanding.latency.svg)

Source: `plots/reqresp_read_outstanding.latency.plot.json`.

![reqresp_read_outstanding cpu](plots/reqresp_read_outstanding.cpu.svg)

Source: `plots/reqresp_read_outstanding.cpu.plot.json`.
