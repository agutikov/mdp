# reqresp_mixed_transfer_256mib

Class `reqresp`; sweep file `tools/bench/sweeps/reqresp_mixed_transfer_256mib.toml`; varied parameter `transfer`; primary metric `messages_per_s` (msg/s).

Mode: orientation numbers included (`--orientation`). Runs: 8 in the numbers, 2 excluded, 0 not run, 0 damaged.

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
| runs | 8 |

## Points

One row per variant and value: the median of the repeats that count, their smallest and largest, the interquartile range, and the spread by the sweep's own statistic (range / median, limit 15 %). A point with no eligible run has no numbers.

| value | variant | status | runs used / read | median | min .. max | IQR (q1 .. q3) | spread | rtt p50 us | rtt p99 us | rtt p99.9 us | cpu ns per request | commit |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 0 | unoptimized | orientation only | 5 / 5 | 28449 | 28366 .. 28718 | 28443 .. 28644 | 1.2% | 2621 | 2884 | 3146 | 27855 | a0411596e25e |
| 256MiB | unoptimized | orientation only | 3 / 5 | 20078 | 19834 .. 21067 | 19956 .. 20572 | 6.1% | 2359 | 5243 | 204936 | 48438 | a0411596e25e |

Median, min, max and IQR are of `messages_per_s`. Every column is in `reqresp_mixed_transfer_256mib.csv`.

## Comparison with the reference variant

No variant has numbers beside a reference at the same value.

## Runs not in the numbers

Listed, never hidden, never in a median.

| run | kind | reasons |
| --- | --- | --- |
| unoptimized.transfer=268435456.r4.78835f88b5 | excluded | placement: Cpus_allowed_list differs from 2,4,6,8: {'xfer': '16'} |
| unoptimized.transfer=268435456.r5.7c12c3eda5 | excluded | placement: Cpus_allowed_list differs from 2,4,6,8: {'xfer': '16'} |

## Plots

![reqresp_mixed_transfer_256mib throughput](plots/reqresp_mixed_transfer_256mib.throughput.svg)

Source: `plots/reqresp_mixed_transfer_256mib.throughput.plot.json`.

![reqresp_mixed_transfer_256mib latency](plots/reqresp_mixed_transfer_256mib.latency.svg)

Source: `plots/reqresp_mixed_transfer_256mib.latency.plot.json`.

![reqresp_mixed_transfer_256mib cpu](plots/reqresp_mixed_transfer_256mib.cpu.svg)

Source: `plots/reqresp_mixed_transfer_256mib.cpu.plot.json`.
