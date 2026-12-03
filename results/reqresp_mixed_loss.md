# reqresp_mixed_loss

Class `reqresp`; sweep file `tools/bench/sweeps/reqresp_mixed_loss.toml`; varied parameter `loss`; primary metric `messages_per_s` (msg/s).

Mode: orientation numbers included (`--orientation`). Runs: 15 in the numbers, 0 excluded, 0 not run, 0 damaged.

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
| runs | 15 |

## Points

One row per variant and value: the median of the repeats that count, their smallest and largest, the interquartile range, and the spread by the sweep's own statistic (range / median, limit 25 %). A point with no eligible run has no numbers.

| value | variant | status | runs used / read | median | min .. max | IQR (q1 .. q3) | spread | rtt p50 us | rtt p99 us | rtt p99.9 us | cpu ns per request | commit |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 0.1 | unoptimized | orientation only | 5 / 5 | 24505 | 24114 .. 25136 | 24405 .. 24642 | 4.2% | 2359 | 4719 | 218104 | 34320 | a0411596e25e |
| 1 | unoptimized | orientation only | 5 / 5 | 10934 | 10761 .. 11028 | 10898 .. 10997 | 2.4% | 2359 | 218104 | 218104 | 45934 | a0411596e25e |
| 5 | unoptimized | orientation only | 5 / 5 | 2758 | 2710 .. 2796 | 2746 .. 2790 | 3.1% | 1180 | 218104 | 603980 | 91078 | a0411596e25e |

Median, min, max and IQR are of `messages_per_s`. Every column is in `reqresp_mixed_loss.csv`.

## Comparison with the reference variant

No variant has numbers beside a reference at the same value.

## Runs not in the numbers

None: every run read is in the numbers.

## Plots

![reqresp_mixed_loss throughput](plots/reqresp_mixed_loss.throughput.svg)

Source: `plots/reqresp_mixed_loss.throughput.plot.json`.

![reqresp_mixed_loss latency](plots/reqresp_mixed_loss.latency.svg)

Source: `plots/reqresp_mixed_loss.latency.plot.json`.

![reqresp_mixed_loss cpu](plots/reqresp_mixed_loss.cpu.svg)

Source: `plots/reqresp_mixed_loss.cpu.plot.json`.

![reqresp_mixed_loss loss](plots/reqresp_mixed_loss.loss.svg)

Source: `plots/reqresp_mixed_loss.loss.plot.json`.
