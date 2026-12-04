# reqresp_recovery_burst

Class `reqresp`; sweep file `tools/bench/sweeps/reqresp_recovery_burst.toml`; varied parameter `burst_drop`; primary metric `messages_per_s` (msg/s).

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
| commit | 31f4656352b6, 8996c066b62e |
| runs | 25 |

## Points

One row per variant and value: the median of the repeats that count, their smallest and largest, the interquartile range, and the spread by the sweep's own statistic (range / median, limit 25 %). A point with no eligible run has no numbers.

| value | variant | status | runs used / read | median | min .. max | IQR (q1 .. q3) | spread | rtt p50 us | rtt p99 us | rtt p99.9 us | cpu ns per request | commit |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | unoptimized | orientation only | 5 / 5 | 33787 | 32931 .. 34523 | 33566 .. 34110 | 4.7% | 1573 | 2884 | 3408 | 42058 | 31f4656352b6, 8996c066b62e |
| 4 | unoptimized | orientation only | 5 / 5 | 33971 | 33856 .. 34416 | 33963 .. 34033 | 1.6% | 1573 | 2884 | 3408 | 41949 | 31f4656352b6, 8996c066b62e |
| 16 | unoptimized | orientation only | 5 / 5 | 34047 | 32877 .. 35081 | 33801 .. 34050 | 6.5% | 1573 | 2884 | 3146 | 41963 | 31f4656352b6 |
| 64 | unoptimized | orientation only | 5 / 5 | 33305 | 33089 .. 33806 | 33284 .. 33663 | 2.2% | 1573 | 2884 | 3408 | 41392 | 31f4656352b6 |
| 256 | unoptimized | orientation only | 5 / 5 | 21421 | 21117 .. 21867 | 21213 .. 21575 | 3.5% | 1573 | 2884 | 3408 | 43382 | 31f4656352b6 |

Median, min, max and IQR are of `messages_per_s`. Every column is in `reqresp_recovery_burst.csv`.

## Comparison with the reference variant

No variant has numbers beside a reference at the same value.

## Runs not in the numbers

None: every run read is in the numbers.

## Plots

![reqresp_recovery_burst throughput](plots/reqresp_recovery_burst.throughput.svg)

Source: `plots/reqresp_recovery_burst.throughput.plot.json`.

![reqresp_recovery_burst latency](plots/reqresp_recovery_burst.latency.svg)

Source: `plots/reqresp_recovery_burst.latency.plot.json`.

![reqresp_recovery_burst cpu](plots/reqresp_recovery_burst.cpu.svg)

Source: `plots/reqresp_recovery_burst.cpu.plot.json`.
