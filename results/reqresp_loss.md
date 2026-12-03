# reqresp_loss

Class `reqresp`; sweep file `tools/bench/sweeps/reqresp_loss.toml`; varied parameter `loss`; primary metric `messages_per_s` (msg/s).

Mode: orientation numbers included (`--orientation`). Runs: 20 in the numbers, 0 excluded, 0 not run, 0 damaged.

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
| commit | a0411596e25e |
| runs | 20 |

## Points

One row per variant and value: the median of the repeats that count, their smallest and largest, the interquartile range, and the spread by the sweep's own statistic (range / median, limit 20 %). A point with no eligible run has no numbers.

| value | variant | status | runs used / read | median | min .. max | IQR (q1 .. q3) | spread | rtt p50 us | rtt p99 us | rtt p99.9 us | cpu ns per request | commit |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 0 | unoptimized | orientation only | 5 / 5 | 28592 | 28241 .. 28643 | 28539 .. 28602 | 1.4% | 2621 | 2884 | 3408 | 27900 | a0411596e25e |
| 0.1 | unoptimized | orientation only | 5 / 5 | 24828 | 24455 .. 24842 | 24799 .. 24839 | 1.6% | 2359 | 3146 | 218104 | 30690 | a0411596e25e |
| 1 | unoptimized | orientation only | 5 / 5 | 10896 | 10698 .. 11088 | 10774 .. 11049 | 3.6% | 2359 | 218104 | 218104 | 44253 | a0411596e25e |
| 5 | unoptimized | orientation only | 5 / 5 | 2677 | 2668 .. 2778 | 2669 .. 2753 | 4.1% | 1311 | 218104 | 603980 | 99366 | a0411596e25e |

Median, min, max and IQR are of `messages_per_s`. Every column is in `reqresp_loss.csv`.

## Comparison with the reference variant

No variant has numbers beside a reference at the same value.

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
