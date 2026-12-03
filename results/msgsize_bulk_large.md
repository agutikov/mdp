# msgsize_bulk_large

Class `bulk`; sweep file `tools/bench/sweeps/msgsize_bulk_large.toml`; varied parameter `size`; primary metric `payload_gbytes_per_s` (GB/s).

Mode: orientation numbers included (`--orientation`). Runs: 30 in the numbers, 15 excluded, 0 not run, 0 damaged.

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
| commit | 9ce03a2ba656, c473e7a49c9a |
| runs | 30 |

## Points

One row per variant and value: the median of the repeats that count, their smallest and largest, the interquartile range, and the spread by the sweep's own statistic (range / median, limit 10 %). A point with no eligible run has no numbers.

| value | variant | status | runs used / read | median | min .. max | IQR (q1 .. q3) | spread | rtt p50 us | rtt p99 us | rtt p99.9 us | cpu ns per byte | commit |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 4MiB | iperf_tcp | no numbers | 0 / 5 | - | - | - | - | - | - | - | - | - |
| 16MiB | iperf_tcp | no numbers | 0 / 5 | - | - | - | - | - | - | - | - | - |
| 64MiB | iperf_tcp | no numbers | 0 / 5 | - | - | - | - | - | - | - | - | - |
| 4MiB | tcp_framed | orientation only | 5 / 5 | 1.823 | 1.777 .. 1.828 | 1.821 .. 1.827 | 2.8% | - | - | - | 1.047 | 9ce03a2ba656 |
| 16MiB | tcp_framed | orientation only | 5 / 5 | 1.763 | 1.718 .. 1.772 | 1.76 .. 1.771 | 3.0% | - | - | - | 1.083 | 9ce03a2ba656 |
| 64MiB | tcp_framed | orientation only | 5 / 5 | 1.712 | 1.672 .. 1.717 | 1.71 .. 1.716 | 2.6% | - | - | - | 1.127 | 9ce03a2ba656 |
| 4MiB | unoptimized | orientation only | 5 / 5 | 1.736 | 1.733 .. 1.754 | 1.735 .. 1.741 | 1.2% | - | - | - | 1.651 | c473e7a49c9a |
| 16MiB | unoptimized | orientation only | 5 / 5 | 1.681 | 1.677 .. 1.685 | 1.678 .. 1.683 | 0.5% | - | - | - | 1.698 | c473e7a49c9a |
| 64MiB | unoptimized | orientation only | 5 / 5 | 1.603 | 1.594 .. 1.611 | 1.602 .. 1.606 | 1.0% | - | - | - | 1.745 | c473e7a49c9a |

Median, min, max and IQR are of `payload_gbytes_per_s`. Every column is in `msgsize_bulk_large.csv`.

## Comparison with the reference variant

Ratio of the medians of `payload_gbytes_per_s` against `unoptimized` at the same value. A ratio within the measured noise bound of 1 is printed as "within noise": 5 % for class `bulk`, or the larger bound of a point that `noise.json` lists as noisier than its class (the column `bound`). The bound was taken: orientation only: AC on, platform_profile performance, governor powersave (intel_pstate active, energy_performance_preference performance, no_turbo 0) on the run's CPUs 2,4,6,8; msgsize_iops and msgsize_bulk at build a1763310baf1, cores_iops and reqresp_cores at 382614a (runner and validation fixes of this stage; the library and the baselines are the same sources).

| value | variant | against | ratio | bound | spread (variant) | spread (reference) | verdict |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 4MiB | tcp_framed | unoptimized | 1.050 | 5 % | 2.8% | 1.2% | within noise (orientation only) |
| 16MiB | tcp_framed | unoptimized | 1.049 | 5 % | 3.0% | 0.5% | within noise (orientation only) |
| 64MiB | tcp_framed | unoptimized | 1.068 | 5 % | 2.6% | 1.0% | higher (orientation only) |

## Runs not in the numbers

Listed, never hidden, never in a median.

| run | kind | reasons |
| --- | --- | --- |
| iperf_tcp.size=16777216.r1.23e517ebfd | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.size=16777216.r2.6d46b0689a | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.size=16777216.r3.4228d78fb1 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.size=16777216.r4.b73fcf057f | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.size=16777216.r5.8073c9609a | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.size=4194304.r1.6cc6470fa9 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.size=4194304.r2.5d781081bf | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.size=4194304.r3.1892a3c624 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.size=4194304.r4.c7d6206fbe | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.size=4194304.r5.09b4e5f3f2 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.size=67108864.r1.e76038baf1 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.size=67108864.r2.3701b67c77 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.size=67108864.r3.a66f08d6f2 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.size=67108864.r4.e538513ca1 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.size=67108864.r5.805a4c3319 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |

## Plots

![msgsize_bulk_large throughput](plots/msgsize_bulk_large.throughput.svg)

Source: `plots/msgsize_bulk_large.throughput.plot.json`.

![msgsize_bulk_large cpu](plots/msgsize_bulk_large.cpu.svg)

Source: `plots/msgsize_bulk_large.cpu.plot.json`.
