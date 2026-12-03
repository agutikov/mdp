# reqresp_mixed_transfer_64mib

Class `reqresp`; sweep file `tools/bench/sweeps/reqresp_mixed_transfer_64mib.toml`; varied parameter `transfer`; primary metric `messages_per_s` (msg/s).

Mode: orientation numbers included (`--orientation`). Runs: 10 in the numbers, 0 excluded, 0 not run, 0 damaged.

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
| runs | 10 |

## Points

One row per variant and value: the median of the repeats that count, their smallest and largest, the interquartile range, and the spread by the sweep's own statistic (range / median, limit 15 %). A point with no eligible run has no numbers.

| value | variant | status | runs used / read | median | min .. max | IQR (q1 .. q3) | spread | rtt p50 us | rtt p99 us | rtt p99.9 us | cpu ns per request | commit |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 0 | unoptimized | orientation only | 5 / 5 | 28473 | 28442 .. 28682 | 28456 .. 28632 | 0.8% | 2621 | 2884 | 3408 | 27632 | a0411596e25e |
| 64MiB | unoptimized | orientation only | 5 / 5 | 25136 | 24559 .. 26035 | 24801 .. 25151 | 5.9% | 2359 | 33554 | 37749 | 37496 | a0411596e25e |

Median, min, max and IQR are of `messages_per_s`. Every column is in `reqresp_mixed_transfer_64mib.csv`.

## Comparison with the reference variant

No variant has numbers beside a reference at the same value.

## Runs not in the numbers

None: every run read is in the numbers.

## Plots

![reqresp_mixed_transfer_64mib throughput](plots/reqresp_mixed_transfer_64mib.throughput.svg)

Source: `plots/reqresp_mixed_transfer_64mib.throughput.plot.json`.

![reqresp_mixed_transfer_64mib latency](plots/reqresp_mixed_transfer_64mib.latency.svg)

Source: `plots/reqresp_mixed_transfer_64mib.latency.plot.json`.

![reqresp_mixed_transfer_64mib cpu](plots/reqresp_mixed_transfer_64mib.cpu.svg)

Source: `plots/reqresp_mixed_transfer_64mib.cpu.plot.json`.
