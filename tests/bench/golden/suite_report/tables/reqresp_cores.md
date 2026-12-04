# reqresp_cores

Class `reqresp`; sweep file `tools/bench/sweeps/reqresp_cores.toml`; varied parameter `cores`; primary metric `messages_per_s` (msg/s).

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

| value | variant | status | runs used / read | median | min .. max | IQR (q1 .. q3) | spread | rtt p50 us | rtt p99 us | rtt p99.9 us | cpu ns per request | commit |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | tcp_framed | orientation only | 5 / 5 | 28855 | 28188 .. 28902 | 28335 .. 28863 | 2.5% | 554.5 | 887.2 | 1164 | 12115 | 0123456789ab |
| 4 | tcp_framed | orientation only | 5 / 5 | 86995 | 83886 .. 87061 | 84676 .. 87056 | 3.7% | 183.9 | 294.3 | 386.2 | 11975 | 0123456789ab |
| 1 | udp_mmsg | orientation only | 5 / 5 | 39194 | 38527 .. 39531 | 38564 .. 39239 | 2.6% | 408.2 | 653.2 | 857.3 | 11990 | 0123456789ab |
| 4 | udp_mmsg | orientation only | 5 / 5 | 116216 | 115057 .. 118918 | 115495 .. 118171 | 3.3% | 137.7 | 220.3 | 289.1 | 12136 | 0123456789ab |
| 1 | unoptimized | orientation only | 5 / 5 | 48054 | 47084 .. 48631 | 48054 .. 48083 | 3.2% | 333.0 | 532.7 | 699.2 | 11837 | 0123456789ab |
| 4 | unoptimized | orientation only | 5 / 5 | 143019 | 142082 .. 146093 | 142624 .. 144188 | 2.8% | 111.9 | 179.0 | 234.9 | 12094 | 0123456789ab |

Median, min, max and IQR are of `messages_per_s`. Every column is in `reqresp_cores.csv`.

## Comparison with the reference variant

Ratio of the medians of `messages_per_s` against `unoptimized` at the same value. A ratio within the measured noise bound of 1 is printed as "within noise": 4 % for class `reqresp`, or the larger bound of a point that `noise.json` lists as noisier than its class (the column `bound`). The bound was taken: orientation only, profile=balanced, governor=powersave.

| value | variant | against | ratio | bound | spread (variant) | spread (reference) | verdict |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | tcp_framed | unoptimized | 0.600 | 4 % | 2.5% | 3.2% | lower (orientation only) |
| 4 | tcp_framed | unoptimized | 0.608 | 4 % | 3.7% | 2.8% | lower (orientation only) |
| 1 | udp_mmsg | unoptimized | 0.816 | 4 % | 2.6% | 3.2% | lower (orientation only) |
| 4 | udp_mmsg | unoptimized | 0.813 | 4 % | 3.3% | 2.8% | lower (orientation only) |

## Runs not in the numbers

None: every run read is in the numbers.

## Plots

![reqresp_cores throughput](plots/reqresp_cores.throughput.svg)

Source: `plots/reqresp_cores.throughput.plot.json`.

![reqresp_cores latency](plots/reqresp_cores.latency.svg)

Source: `plots/reqresp_cores.latency.plot.json`.

![reqresp_cores cpu](plots/reqresp_cores.cpu.svg)

Source: `plots/reqresp_cores.cpu.plot.json`.
