# reqresp_incast

Class `reqresp`; sweep file `tools/bench/sweeps/reqresp_incast.toml`; varied parameter `peers`; primary metric `messages_per_s` (msg/s).

Mode: orientation numbers included (`--orientation`). Runs: 67 in the numbers, 3 excluded, 0 not run, 0 damaged.

> **ORIENTATION ONLY: at least one run in the numbers below was taken off mains power or outside the performance profile, or with the --quick override. These are not results.**

## Environment fingerprint

What the runs in the numbers ran on.

| field | value |
| --- | --- |
| kernel | 7.3.4-3-MANJARO |
| cpu | Intel(R) Core(TM) i9-14900HX, 32 logical |
| governor | powersave x32 |
| power | profile balanced, mains on |
| build | release O3 |
| interfaces | lo mtu 65536 |
| label | orientation only: profile=balanced, ac=True, governor=powersave |
| commit | 484319daabbc |
| runs | 67 |

## Points

One row per variant and value: the median of the repeats that count, their smallest and largest, the interquartile range, and the spread by the sweep's own statistic (range / median, limit 15 %). A point with no eligible run has no numbers.

| value | variant | status | runs used / read | median | min .. max | IQR (q1 .. q3) | spread | rtt p50 us | rtt p99 us | rtt p99.9 us | cpu ns per request | commit |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | tcp_framed | orientation only | 2 / 5 | 88535 | 88403 .. 88668 | 88469 .. 88602 | 0.3% | 114.7 | 237.6 | 327.7 | 16295 | 484319daabbc |
| 2 | tcp_framed | orientation only | 5 / 5 | 114168 | 112911 .. 114653 | 114137 .. 114380 | 1.5% | 294.9 | 327.7 | 426.0 | 16993 | 484319daabbc |
| 4 | tcp_framed | orientation only | 5 / 5 | 113773 | 113411 .. 114068 | 113593 .. 114032 | 0.6% | 589.8 | 655.4 | 786.4 | 17767 | 484319daabbc |
| 8 | tcp_framed | orientation only | 5 / 5 | 113554 | 110321 .. 113664 | 113506 .. 113646 | 2.9% | 1180 | 1311 | 1573 | 17947 | 484319daabbc |
| 16 | tcp_framed | orientation only | 5 / 5 | 114191 | 110032 .. 114703 | 113235 .. 114309 | 4.1% | 2359 | 2621 | 2884 | 18238 | 484319daabbc |
| 32 | tcp_framed | orientation only | 5 / 5 | 117416 | 115708 .. 119069 | 116641 .. 118731 | 2.9% | 4719 | 5243 | 5243 | 19254 | 484319daabbc |
| 64 | tcp_framed | orientation only | 5 / 5 | 150543 | 148007 .. 151467 | 149120 .. 150830 | 2.3% | 9437 | 10486 | 10486 | 19448 | 484319daabbc |
| 1 | unoptimized | orientation only | 5 / 5 | 10251 | 10202 .. 10469 | 10212 .. 10269 | 2.6% | 1311 | 2621 | 2884 | 79462 | 484319daabbc |
| 2 | unoptimized | orientation only | 5 / 5 | 20907 | 20518 .. 21148 | 20614 .. 21054 | 3.0% | 1311 | 2884 | 3146 | 65378 | 484319daabbc |
| 4 | unoptimized | orientation only | 5 / 5 | 40340 | 40197 .. 40527 | 40336 .. 40434 | 0.8% | 1442 | 3146 | 3670 | 48750 | 484319daabbc |
| 8 | unoptimized | orientation only | 5 / 5 | 74696 | 74122 .. 74789 | 74568 .. 74784 | 0.9% | 1704 | 3408 | 3670 | 36468 | 484319daabbc |
| 16 | unoptimized | orientation only | 5 / 5 | 117796 | 117616 .. 118157 | 117762 .. 118051 | 0.5% | 2359 | 4194 | 5243 | 35768 | 484319daabbc |
| 32 | unoptimized | orientation only | 5 / 5 | 133539 | 133047 .. 134719 | 133201 .. 133902 | 1.3% | 3932 | 6816 | 8389 | 40263 | 484319daabbc |
| 64 | unoptimized | orientation only | 5 / 5 | 182402 | 160442 .. 198905 | 173563 .. 190162 | 21.1% | 7340 | 12583 | 14680 | 45511 | 484319daabbc |

Median, min, max and IQR are of `messages_per_s`. Every column is in `reqresp_incast.csv`.

## Comparison with the reference variant

Ratio of the medians of `messages_per_s` against `unoptimized` at the same value. A ratio within the measured noise bound of 1 is printed as "within noise": 6 % for class `reqresp`, or the larger bound of a point that `noise.json` lists as noisier than its class (the column `bound`). The bound was taken: orientation only: AC on, platform_profile performance, governor powersave (intel_pstate active, energy_performance_preference performance, no_turbo 0) on the run's CPUs 2,4,6,8; msgsize_iops and msgsize_bulk at build a1763310baf1, cores_iops and reqresp_cores at 382614a (runner and validation fixes of this stage; the library and the baselines are the same sources).

| value | variant | against | ratio | bound | spread (variant) | spread (reference) | verdict |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | tcp_framed | unoptimized | 8.636 | 6 % | 0.3% | 2.6% | higher (orientation only) |
| 2 | tcp_framed | unoptimized | 5.461 | 6 % | 1.5% | 3.0% | higher (orientation only) |
| 4 | tcp_framed | unoptimized | 2.820 | 6 % | 0.6% | 0.8% | higher (orientation only) |
| 8 | tcp_framed | unoptimized | 1.520 | 6 % | 2.9% | 0.9% | higher (orientation only) |
| 16 | tcp_framed | unoptimized | 0.969 | 6 % | 4.1% | 0.5% | within noise (orientation only) |
| 32 | tcp_framed | unoptimized | 0.879 | 6 % | 2.9% | 1.3% | lower (orientation only) |
| 64 | tcp_framed | unoptimized | 0.825 | 6 % | 2.3% | 21.1% | lower (orientation only) |

## Runs not in the numbers

Listed, never hidden, never in a median.

| run | kind | reasons |
| --- | --- | --- |
| tcp_framed.peers=1.r1.e0e109a359 | excluded | collector_missing: resp: stability unavailable (t_ms does not increase: no variance is claimed) |
| tcp_framed.peers=1.r2.6ffce7c371 | excluded | collector_missing: resp: stability unavailable (t_ms does not increase: no variance is claimed) |
| tcp_framed.peers=1.r5.5c69b4dc80 | excluded | collector_missing: resp: stability unavailable (t_ms does not increase: no variance is claimed) |

## Plots

![reqresp_incast throughput](plots/reqresp_incast.throughput.svg)

Source: `plots/reqresp_incast.throughput.plot.json`.

![reqresp_incast latency](plots/reqresp_incast.latency.svg)

Source: `plots/reqresp_incast.latency.plot.json`.

![reqresp_incast cpu](plots/reqresp_incast.cpu.svg)

Source: `plots/reqresp_incast.cpu.plot.json`.
