# reqresp_loss

Class `reqresp`; sweep file `tools/bench/sweeps/reqresp_loss.toml`; varied parameter `loss`; primary metric `messages_per_s` (msg/s).

Mode: orientation numbers included (`--orientation`). Runs: 24 in the numbers, 0 excluded, 0 not run, 0 damaged.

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
| runs | 24 |

## Points

One row per variant and value: the median of the repeats that count, their smallest and largest, the interquartile range, and the spread by the sweep's own statistic (range / median, limit 20 %). A point with no eligible run has no numbers.

| value | variant | status | runs used / read | median | min .. max | IQR (q1 .. q3) | spread | rtt p50 us | rtt p99 us | rtt p99.9 us | cpu ns per request | commit |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 0 | tcp_framed | result | 3 / 3 | 46966 | 45888 .. 49327 | 46427 .. 48146 | 7.3% | 340.7 | 851.7 | 2044 | 15520 | 0123456789ab |
| 0.1 | tcp_framed | result | 3 / 3 | 45256 | 45036 .. 45362 | 45146 .. 45309 | 0.7% | 353.5 | 883.9 | 2121 | 15563 | 0123456789ab |
| 1 | tcp_framed | result | 3 / 3 | 34947 | 33253 .. 35359 | 34100 .. 35153 | 6.0% | 457.8 | 1145 | 2747 | 15706 | 0123456789ab |
| 5 | tcp_framed | result | 3 / 3 | 14328 | 14235 .. 14829 | 14282 .. 14579 | 4.1% | 1117 | 2792 | 6700 | 15748 | 0123456789ab |
| 0 | unoptimized | result | 3 / 3 | 30145 | 29329 .. 30425 | 29737 .. 30285 | 3.6% | 530.8 | 1327 | 3185 | 35320 | 0123456789ab |
| 0.1 | unoptimized | result | 3 / 3 | 29407 | 29001 .. 30000 | 29204 .. 29704 | 3.4% | 544.1 | 1360 | 3264 | 35719 | 0123456789ab |
| 1 | unoptimized | result | 3 / 3 | 21025 | 20785 .. 22104 | 20905 .. 21564 | 6.3% | 761.0 | 1903 | 4566 | 36141 | 0123456789ab |
| 5 | unoptimized | result | 3 / 3 | 9158 | 9124 .. 9609 | 9141 .. 9384 | 5.3% | 1747 | 4368 | 10483 | 36254 | 0123456789ab |

Median, min, max and IQR are of `messages_per_s`. Every column is in `reqresp_loss.csv`.

## Comparison with the reference variant

Ratio of the medians of `messages_per_s` against `unoptimized` at the same value. A ratio within the measured noise bound of 1 is printed as "within noise": 8 % for class `reqresp`, or the larger bound of a point that `noise.json` lists as noisier than its class (the column `bound`). The bound was taken: synthetic fixture: not a measurement.

| value | variant | against | ratio | bound | spread (variant) | spread (reference) | verdict |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 0 | tcp_framed | unoptimized | 1.558 | 8 % | 7.3% | 3.6% | higher |
| 0.1 | tcp_framed | unoptimized | 1.539 | 8 % | 0.7% | 3.4% | higher |
| 1 | tcp_framed | unoptimized | 1.662 | 8 % | 6.0% | 6.3% | higher |
| 5 | tcp_framed | unoptimized | 1.564 | 8 % | 4.1% | 5.3% | higher |

## Runs not in the numbers

None: every run read is in the numbers.

## Plots

![reqresp_loss throughput](plots/reqresp_loss.throughput.svg)

Source: `plots/reqresp_loss.throughput.plot.json`.

![reqresp_loss latency](plots/reqresp_loss.latency.svg)

Source: `plots/reqresp_loss.latency.plot.json`.

![reqresp_loss cpu](plots/reqresp_loss.cpu.svg)

Source: `plots/reqresp_loss.cpu.plot.json`.

![reqresp_loss loss](plots/reqresp_loss.loss.svg)

Source: `plots/reqresp_loss.loss.plot.json`.
