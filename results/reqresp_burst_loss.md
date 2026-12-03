# reqresp_burst_loss

Class `reqresp`; sweep file `tools/bench/sweeps/reqresp_burst_loss.toml`; varied parameter `burst_loss`; primary metric `messages_per_s` (msg/s).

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

One row per variant and value: the median of the repeats that count, their smallest and largest, the interquartile range, and the spread by the sweep's own statistic (range / median, limit 25 %). A point with no eligible run has no numbers.

| value | variant | status | runs used / read | median | min .. max | IQR (q1 .. q3) | spread | rtt p50 us | rtt p99 us | rtt p99.9 us | cpu ns per request | commit |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1/16 | unoptimized | orientation only | 5 / 5 | 10666 | 10622 .. 10795 | 10654 .. 10685 | 1.6% | 2359 | 218104 | 218104 | 40381 | a0411596e25e |
| 1/1 | unoptimized | orientation only | 5 / 5 | 10723 | 10701 .. 10831 | 10714 .. 10755 | 1.2% | 2359 | 218104 | 218104 | 46201 | a0411596e25e |
| 1/4 | unoptimized | orientation only | 5 / 5 | 10806 | 10779 .. 10877 | 10787 .. 10831 | 0.9% | 2359 | 218104 | 218104 | 44972 | a0411596e25e |
| 1/64 | unoptimized | orientation only | 5 / 5 | 10296 | 10296 .. 10297 | 10296 .. 10297 | 0.0% | 2359 | 402653 | 404379 | 33368 | a0411596e25e |

Median, min, max and IQR are of `messages_per_s`. Every column is in `reqresp_burst_loss.csv`.

## Comparison with the reference variant

No variant has numbers beside a reference at the same value.

## Runs not in the numbers

None: every run read is in the numbers.

## Plots

![reqresp_burst_loss throughput](plots/reqresp_burst_loss.throughput.svg)

Source: `plots/reqresp_burst_loss.throughput.plot.json`.

![reqresp_burst_loss latency](plots/reqresp_burst_loss.latency.svg)

Source: `plots/reqresp_burst_loss.latency.plot.json`.

![reqresp_burst_loss cpu](plots/reqresp_burst_loss.cpu.svg)

Source: `plots/reqresp_burst_loss.cpu.plot.json`.
