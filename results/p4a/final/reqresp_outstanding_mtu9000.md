# reqresp_outstanding_mtu9000

Class `reqresp`; sweep file `tools/bench/sweeps/reqresp_outstanding_mtu9000.toml`; varied parameter `outstanding`; primary metric `messages_per_s` (msg/s).

Mode: orientation numbers included (`--orientation`). Runs: 65 in the numbers, 0 excluded, 0 not run, 0 damaged.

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
| commit | 8f5e0745f915 |
| runs | 65 |

## Points

One row per variant and value: the median of the repeats that count, their smallest and largest, the interquartile range, and the spread by the sweep's own statistic (range / median, limit 10 %). A point with no eligible run has no numbers.

| value | variant | status | runs used / read | median | min .. max | IQR (q1 .. q3) | spread | rtt p50 us | rtt p99 us | rtt p99.9 us | cpu ns per request | commit |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | unoptimized | orientation only | 5 / 5 | 743.2 | 739.1 .. 761.6 | 741.2 .. 750.4 | 3.0% | 1180 | 2359 | 2359 | 226406 | 8f5e0745f915 |
| 2 | unoptimized | orientation only | 5 / 5 | 1409 | 1393 .. 1444 | 1408 .. 1418 | 3.6% | 1180 | 2359 | 2359 | 149927 | 8f5e0745f915 |
| 4 | unoptimized | orientation only | 5 / 5 | 2649 | 2637 .. 2724 | 2642 .. 2669 | 3.3% | 1180 | 2359 | 2621 | 104285 | 8f5e0745f915 |
| 8 | unoptimized | orientation only | 5 / 5 | 4786 | 4730 .. 4958 | 4763 .. 4869 | 4.8% | 1442 | 2621 | 2621 | 70866 | 8f5e0745f915 |
| 16 | unoptimized | orientation only | 5 / 5 | 8655 | 8639 .. 8791 | 8651 .. 8705 | 1.7% | 2359 | 2621 | 2884 | 48484 | 8f5e0745f915 |
| 32 | unoptimized | orientation only | 5 / 5 | 15883 | 15710 .. 16027 | 15739 .. 15919 | 2.0% | 2359 | 2884 | 3146 | 36338 | 8f5e0745f915 |
| 64 | unoptimized | orientation only | 5 / 5 | 28571 | 28525 .. 28954 | 28560 .. 28872 | 1.5% | 2621 | 3146 | 3408 | 28707 | 8f5e0745f915 |
| 128 | unoptimized | orientation only | 5 / 5 | 55216 | 54510 .. 55457 | 54648 .. 55424 | 1.7% | 2621 | 3408 | 3670 | 22919 | 8f5e0745f915 |
| 256 | unoptimized | orientation only | 5 / 5 | 94487 | 93746 .. 94693 | 94415 .. 94668 | 1.0% | 2884 | 3932 | 4194 | 20296 | 8f5e0745f915 |
| 512 | unoptimized | orientation only | 5 / 5 | 128949 | 125181 .. 130006 | 125914 .. 129477 | 3.7% | 3670 | 5767 | 6291 | 19674 | 8f5e0745f915 |
| 1024 | unoptimized | orientation only | 5 / 5 | 142913 | 138600 .. 143458 | 141864 .. 143004 | 3.4% | 6816 | 9437 | 11534 | 19699 | 8f5e0745f915 |
| 2048 | unoptimized | orientation only | 5 / 5 | 142405 | 138828 .. 142877 | 141334 .. 142812 | 2.8% | 13631 | 16777 | 20972 | 19908 | 8f5e0745f915 |
| 4096 | unoptimized | orientation only | 5 / 5 | 141781 | 139088 .. 142922 | 141043 .. 142562 | 2.7% | 29360 | 33554 | 37749 | 20140 | 8f5e0745f915 |

Median, min, max and IQR are of `messages_per_s`. Every column is in `reqresp_outstanding_mtu9000.csv`.

## Comparison with the reference variant

No variant has numbers beside a reference at the same value.

## Runs not in the numbers

None: every run read is in the numbers.

## Plots

![reqresp_outstanding_mtu9000 throughput](plots/reqresp_outstanding_mtu9000.throughput.svg)

Source: `plots/reqresp_outstanding_mtu9000.throughput.plot.json`.

![reqresp_outstanding_mtu9000 latency](plots/reqresp_outstanding_mtu9000.latency.svg)

Source: `plots/reqresp_outstanding_mtu9000.latency.plot.json`.

![reqresp_outstanding_mtu9000 cpu](plots/reqresp_outstanding_mtu9000.cpu.svg)

Source: `plots/reqresp_outstanding_mtu9000.cpu.plot.json`.
