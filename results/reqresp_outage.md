# reqresp_outage

Class `reqresp`; sweep file `tools/bench/sweeps/reqresp_outage.toml`; varied parameter `outage`; primary metric `messages_per_s` (msg/s).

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
| commit | 31f4656352b6, 8996c066b62e |
| runs | 20 |

## Points

One row per variant and value: the median of the repeats that count, their smallest and largest, the interquartile range, and the spread by the sweep's own statistic (range / median, limit 25 %). A point with no eligible run has no numbers.

| value | variant | status | runs used / read | median | min .. max | IQR (q1 .. q3) | spread | rtt p50 us | rtt p99 us | rtt p99.9 us | cpu ns per request | commit |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 0 | unoptimized | orientation only | 5 / 5 | 32846 | 32409 .. 33080 | 32809 .. 32972 | 2.0% | 1704 | 2884 | 3408 | 42986 | 31f4656352b6 |
| 0.5 | unoptimized | orientation only | 5 / 5 | 34875 | 34161 .. 34949 | 34835 .. 34911 | 2.3% | 1442 | 2884 | 3146 | 41202 | 31f4656352b6, 8996c066b62e |
| 2 | unoptimized | orientation only | 5 / 5 | 32625 | 32157 .. 32942 | 32310 .. 32724 | 2.4% | 1573 | 2884 | 3146 | 41992 | 31f4656352b6 |
| 5 | unoptimized | orientation only | 5 / 5 | 26584 | 26480 .. 27807 | 26547 .. 26959 | 5.0% | 1573 | 2884 | 3146 | 42059 | 31f4656352b6 |

Median, min, max and IQR are of `messages_per_s`. Every column is in `reqresp_outage.csv`.

## Comparison with the reference variant

No variant has numbers beside a reference at the same value.

## Runs not in the numbers

None: every run read is in the numbers.

## Plots

![reqresp_outage throughput](plots/reqresp_outage.throughput.svg)

Source: `plots/reqresp_outage.throughput.plot.json`.

![reqresp_outage latency](plots/reqresp_outage.latency.svg)

Source: `plots/reqresp_outage.latency.plot.json`.

![reqresp_outage cpu](plots/reqresp_outage.cpu.svg)

Source: `plots/reqresp_outage.cpu.plot.json`.
