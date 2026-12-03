# reqresp_rtt

Class `reqresp`; sweep file `tools/bench/sweeps/reqresp_rtt.toml`; varied parameter `rtt`; primary metric `messages_per_s` (msg/s).

Mode: orientation numbers included (`--orientation`). Runs: 18 in the numbers, 0 excluded, 0 not run, 0 damaged.

## Environment fingerprint

What the runs in the numbers ran on.

| field | value |
| --- | --- |
| kernel | 6.0.0-fixture |
| cpu | Synthetic CPU, 8 logical |
| governor | performance x8 |
| power | profile performance, mains on |
| build | release O3 |
| interfaces | lo mtu 65536 |
| label | synthetic fixture record: not a measurement |
| commit | 0123456789ab |
| runs | 18 |

## Points

One row per variant and value: the median of the repeats that count, their smallest and largest, the interquartile range, and the spread by the sweep's own statistic (range / median, limit 10 %). A point with no eligible run has no numbers.

| value | variant | status | runs used / read | median | min .. max | IQR (q1 .. q3) | spread | rtt p50 us | rtt p99 us | rtt p99.9 us | cpu ns per request | commit |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| native | tcp_framed | result | 3 / 3 | 250747 | 241064 .. 252957 | 245905 .. 251852 | 4.7% | 60 | 78 | 108.0 | 15993 | 0123456789ab |
| 0.001 | tcp_framed | result | 3 / 3 | 14258 | 13819 .. 14285 | 14039 .. 14272 | 3.3% | 1060 | 1378 | 1908 | 15931 | 0123456789ab |
| 0.01 | tcp_framed | result | 3 / 3 | 1498 | 1432 .. 1498 | 1465 .. 1498 | 4.4% | 10060 | 13078 | 18108 | 15353 | 0123456789ab |
| native | unoptimized | result | 3 / 3 | 243256 | 242774 .. 243268 | 243015 .. 243262 | 0.2% | 60 | 78 | 108.0 | 36755 | 0123456789ab |
| 0.001 | unoptimized | result | 3 / 3 | 13800 | 13322 .. 13902 | 13561 .. 13851 | 4.2% | 1060 | 1378 | 1908 | 36050 | 0123456789ab |
| 0.01 | unoptimized | result | 3 / 3 | 1415 | 1393 .. 1470 | 1404 .. 1442 | 5.4% | 10060 | 13078 | 18108 | 36401 | 0123456789ab |

Median, min, max and IQR are of `messages_per_s`. Every column is in `reqresp_rtt.csv`.

## Comparison with the reference variant

Ratio of the medians of `messages_per_s` against `unoptimized` at the same value. A ratio within the measured noise bound of 1 is printed as "within noise": 8 % for class `reqresp`, or the larger bound of a point that `noise.json` lists as noisier than its class (the column `bound`). The bound was taken: synthetic fixture: not a measurement.

| value | variant | against | ratio | bound | spread (variant) | spread (reference) | verdict |
| --- | --- | --- | --- | --- | --- | --- | --- |
| native | tcp_framed | unoptimized | 1.031 | 8 % | 4.7% | 0.2% | within noise |
| 0.001 | tcp_framed | unoptimized | 1.033 | 8 % | 3.3% | 4.2% | within noise |
| 0.01 | tcp_framed | unoptimized | 1.059 | 8 % | 4.4% | 5.4% | within noise |

## Runs not in the numbers

None: every run read is in the numbers.

## Plots

![reqresp_rtt throughput](plots/reqresp_rtt.throughput.svg)

Source: `plots/reqresp_rtt.throughput.plot.json`.

![reqresp_rtt latency](plots/reqresp_rtt.latency.svg)

Source: `plots/reqresp_rtt.latency.plot.json`.

![reqresp_rtt cpu](plots/reqresp_rtt.cpu.svg)

Source: `plots/reqresp_rtt.cpu.plot.json`.

![reqresp_rtt rtt](plots/reqresp_rtt.rtt.svg)

Source: `plots/reqresp_rtt.rtt.plot.json`.
