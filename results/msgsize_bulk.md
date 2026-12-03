# msgsize_bulk

Class `bulk`; sweep file `tools/bench/sweeps/msgsize_bulk.toml`; varied parameter `size`; primary metric `payload_gbytes_per_s` (GB/s).

Mode: orientation numbers included (`--orientation`). Runs: 25 in the numbers, 25 excluded, 0 not run, 0 damaged.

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
| commit | a1763310baf1, c473e7a49c9a |
| runs | 25 |

## Points

One row per variant and value: the median of the repeats that count, their smallest and largest, the interquartile range, and the spread by the sweep's own statistic (range / median, limit 10 %). A point with no eligible run has no numbers.

| value | variant | status | runs used / read | median | min .. max | IQR (q1 .. q3) | spread | rtt p50 us | rtt p99 us | rtt p99.9 us | cpu ns per byte | commit |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1MiB | iperf_tcp | no numbers | 0 / 5 | - | - | - | - | - | - | - | - | - |
| 4MiB | iperf_tcp | no numbers | 0 / 5 | - | - | - | - | - | - | - | - | - |
| 1MiB | tcp_framed | orientation only | 5 / 5 | 1.823 | 1.804 .. 1.834 | 1.82 .. 1.826 | 1.6% | - | - | - | 1.047 | a1763310baf1 |
| 4MiB | tcp_framed | orientation only | 5 / 5 | 1.779 | 1.771 .. 1.805 | 1.776 .. 1.786 | 1.9% | - | - | - | 1.07 | a1763310baf1 |
| 1MiB | udp_mmsg | orientation only | 5 / 5 | 0.6644 | 0.662 .. 0.6669 | 0.6642 .. 0.6665 | 0.7% | - | - | - | 2.248 | a1763310baf1 |
| 4MiB | udp_mmsg | no numbers | 0 / 5 | - | - | - | - | - | - | - | - | - |
| 1MiB | unoptimized | orientation only | 10 / 10 | 0.7519 | 0.7443 .. 0.7627 | 0.7472 .. 0.7588 | 2.4% | - | - | - | 2.856 | a1763310baf1, c473e7a49c9a |
| 4MiB | unoptimized | no numbers | 0 / 10 | - | - | - | - | - | - | - | - | - |

Median, min, max and IQR are of `payload_gbytes_per_s`. Every column is in `msgsize_bulk.csv`.

## Comparison with the reference variant

Ratio of the medians of `payload_gbytes_per_s` against `unoptimized` at the same value. A ratio within the measured noise bound of 1 is printed as "within noise": 5 % for class `bulk`, or the larger bound of a point that `noise.json` lists as noisier than its class (the column `bound`). The bound was taken: orientation only: AC on, platform_profile performance, governor powersave (intel_pstate active, energy_performance_preference performance, no_turbo 0) on the run's CPUs 2,4,6,8; msgsize_iops and msgsize_bulk at build a1763310baf1, cores_iops and reqresp_cores at 382614a (runner and validation fixes of this stage; the library and the baselines are the same sources).

| value | variant | against | ratio | bound | spread (variant) | spread (reference) | verdict |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 1MiB | tcp_framed | unoptimized | 2.424 | 5 % | 1.6% | 2.4% | higher (orientation only) |
| 1MiB | udp_mmsg | unoptimized | 0.884 | 5 % | 0.7% | 2.4% | lower (orientation only) |

## Runs not in the numbers

Listed, never hidden, never in a median.

| run | kind | reasons |
| --- | --- | --- |
| iperf_tcp.size=1048576.r1.27e4f2a5d1 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.size=1048576.r2.43468e629e | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.size=1048576.r3.01c5cb2a0f | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.size=1048576.r4.b542424177 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.size=1048576.r5.ce196c89d2 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.size=4194304.r1.66458467a2 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.size=4194304.r2.60cc26820a | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.size=4194304.r3.131131e72e | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.size=4194304.r4.c950087dc7 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.size=4194304.r5.5af3012661 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| udp_mmsg.size=4194304.r1.87cd625730 | excluded | verdict_failed: bounded_memory |
| udp_mmsg.size=4194304.r2.81454d0d17 | excluded | verdict_failed: bounded_memory |
| udp_mmsg.size=4194304.r3.ceb123576e | excluded | verdict_failed: bounded_memory |
| udp_mmsg.size=4194304.r4.9a36515a1a | excluded | verdict_failed: bounded_memory |
| udp_mmsg.size=4194304.r5.c65812b24c | excluded | verdict_failed: bounded_memory |
| unoptimized.size=4194304.r1.2ca1724da9 | excluded | verdict_failed: bounded_memory |
| unoptimized.size=4194304.r1.8f538b2659 | excluded | verdict_failed: bounded_memory |
| unoptimized.size=4194304.r2.50cdc074f9 | excluded | verdict_failed: bounded_memory |
| unoptimized.size=4194304.r2.eff597e034 | excluded | verdict_failed: bounded_memory |
| unoptimized.size=4194304.r3.77f29ca21b | excluded | verdict_failed: bounded_memory |
| unoptimized.size=4194304.r3.ba09fd6436 | excluded | verdict_failed: bounded_memory |
| unoptimized.size=4194304.r4.396e649747 | excluded | verdict_failed: bounded_memory |
| unoptimized.size=4194304.r4.5b2f02d579 | excluded | verdict_failed: bounded_memory |
| unoptimized.size=4194304.r5.5faf1c2277 | excluded | verdict_failed: bounded_memory |
| unoptimized.size=4194304.r5.8dece0e27d | excluded | verdict_failed: bounded_memory |

## Plots

![msgsize_bulk throughput](plots/msgsize_bulk.throughput.svg)

Source: `plots/msgsize_bulk.throughput.plot.json`.

![msgsize_bulk cpu](plots/msgsize_bulk.cpu.svg)

Source: `plots/msgsize_bulk.cpu.plot.json`.
