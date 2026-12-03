# offered_load_iops

Class `iops`; sweep file `tools/bench/sweeps/offered_load_iops.toml`; varied parameter `offered_load`; primary metric `messages_per_s` (msg/s).

Mode: orientation numbers included (`--orientation`). Runs: 103 in the numbers, 37 excluded, 0 not run, 0 damaged.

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
| commit | 7c9e522b2f33 |
| runs | 103 |

## Points

One row per variant and value: the median of the repeats that count, their smallest and largest, the interquartile range, and the spread by the sweep's own statistic (range / median, limit 15 %). A point with no eligible run has no numbers.

| value | variant | status | runs used / read | median | min .. max | IQR (q1 .. q3) | spread | rtt p50 us | rtt p99 us | rtt p99.9 us | cpu ns per message | commit |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 10 | iperf_udp | no numbers | 0 / 5 | - | - | - | - | - | - | - | - | - |
| 25 | iperf_udp | no numbers | 0 / 5 | - | - | - | - | - | - | - | - | - |
| 50 | iperf_udp | no numbers | 0 / 5 | - | - | - | - | - | - | - | - | - |
| 75 | iperf_udp | no numbers | 0 / 5 | - | - | - | - | - | - | - | - | - |
| 90 | iperf_udp | no numbers | 0 / 5 | - | - | - | - | - | - | - | - | - |
| 100 | iperf_udp | no numbers | 0 / 5 | - | - | - | - | - | - | - | - | - |
| overload | iperf_udp | no numbers | 0 / 5 | - | - | - | - | - | - | - | - | - |
| 10 | tcp_framed | orientation only | 3 / 5 | 33005 | 33005 .. 33005 | 33005 .. 33005 | 0.0% | - | - | - | 34069 | 7c9e522b2f33 |
| 25 | tcp_framed | orientation only | 5 / 5 | 82984 | 82984 .. 82984 | 82984 .. 82984 | 0.0% | - | - | - | 15795 | 7c9e522b2f33 |
| 50 | tcp_framed | orientation only | 5 / 5 | 164116 | 164116 .. 164116 | 164116 .. 164116 | 0.0% | - | - | - | 8833 | 7c9e522b2f33 |
| 75 | tcp_framed | orientation only | 5 / 5 | 252033 | 252033 .. 252033 | 252033 .. 252033 | 0.0% | - | - | - | 5895 | 7c9e522b2f33 |
| 90 | tcp_framed | orientation only | 5 / 5 | 299202 | 299202 .. 299202 | 299202 .. 299202 | 0.0% | - | - | - | 4957 | 7c9e522b2f33 |
| 100 | tcp_framed | orientation only | 5 / 5 | 330418 | 327776 .. 333207 | 330244 .. 331190 | 1.6% | - | - | - | 4556 | 7c9e522b2f33 |
| overload | tcp_framed | orientation only | 5 / 5 | 331081 | 330408 .. 335049 | 330668 .. 332382 | 1.4% | - | - | - | 4553 | 7c9e522b2f33 |
| 10 | udp_mmsg | orientation only | 5 / 5 | 49019 | 49019 .. 49019 | 49019 .. 49019 | 0.0% | - | - | - | 23579 | 7c9e522b2f33 |
| 25 | udp_mmsg | orientation only | 5 / 5 | 124198 | 124198 .. 124198 | 124198 .. 124198 | 0.0% | - | - | - | 11183 | 7c9e522b2f33 |
| 50 | udp_mmsg | orientation only | 5 / 5 | 244156 | 244156 .. 244156 | 244156 .. 244156 | 0.0% | - | - | - | 6271 | 7c9e522b2f33 |
| 75 | udp_mmsg | orientation only | 5 / 5 | 370285 | 370285 .. 370285 | 370285 .. 370285 | 0.0% | - | - | - | 4170 | 7c9e522b2f33 |
| 90 | udp_mmsg | orientation only | 5 / 5 | 439986 | 439986 .. 439986 | 439986 .. 439986 | 0.0% | - | - | - | 3510 | 7c9e522b2f33 |
| 100 | udp_mmsg | orientation only | 5 / 5 | 488270 | 484393 .. 488271 | 488191 .. 488270 | 0.8% | - | - | - | 2981 | 7c9e522b2f33 |
| overload | udp_mmsg | orientation only | 5 / 5 | 491535 | 488573 .. 492663 | 491285 .. 492482 | 0.8% | - | - | - | 2941 | 7c9e522b2f33 |
| 10 | unoptimized | orientation only | 5 / 5 | 21847 | 21847 .. 21851 | 21847 .. 21848 | 0.0% | - | - | - | 58476 | 7c9e522b2f33 |
| 25 | unoptimized | orientation only | 5 / 5 | 60719 | 60711 .. 60726 | 60718 .. 60725 | 0.0% | - | - | - | 25074 | 7c9e522b2f33 |
| 50 | unoptimized | orientation only | 5 / 5 | 121582 | 121558 .. 121589 | 121580 .. 121585 | 0.0% | - | - | - | 15661 | 7c9e522b2f33 |
| 75 | unoptimized | orientation only | 5 / 5 | 187063 | 187037 .. 187089 | 187047 .. 187075 | 0.0% | - | - | - | 12162 | 7c9e522b2f33 |
| 90 | unoptimized | orientation only | 5 / 5 | 218790 | 218771 .. 218800 | 218785 .. 218797 | 0.0% | - | - | - | 11170 | 7c9e522b2f33 |
| 100 | unoptimized | orientation only | 5 / 5 | 238702 | 238683 .. 238724 | 238692 .. 238707 | 0.0% | - | - | - | 10578 | 7c9e522b2f33 |
| overload | unoptimized | orientation only | 5 / 5 | 142959 | 122809 .. 148038 | 126137 .. 143281 | 17.6% | - | - | - | 12870 | 7c9e522b2f33 |

Median, min, max and IQR are of `messages_per_s`. Every column is in `offered_load_iops.csv`.

## Comparison with the reference variant

Ratio of the medians of `messages_per_s` against `unoptimized` at the same value. A ratio within the measured noise bound of 1 is printed as "within noise": 6 % for class `iops`, or the larger bound of a point that `noise.json` lists as noisier than its class (the column `bound`). The bound was taken: orientation only: AC on, platform_profile performance, governor powersave (intel_pstate active, energy_performance_preference performance, no_turbo 0) on the run's CPUs 2,4,6,8; msgsize_iops and msgsize_bulk at build a1763310baf1, cores_iops and reqresp_cores at 382614a (runner and validation fixes of this stage; the library and the baselines are the same sources).

| value | variant | against | ratio | bound | spread (variant) | spread (reference) | verdict |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 10 | tcp_framed | unoptimized | 1.511 | 6 % | 0.0% | 0.0% | higher (orientation only) |
| 25 | tcp_framed | unoptimized | 1.367 | 6 % | 0.0% | 0.0% | higher (orientation only) |
| 50 | tcp_framed | unoptimized | 1.350 | 6 % | 0.0% | 0.0% | higher (orientation only) |
| 75 | tcp_framed | unoptimized | 1.347 | 6 % | 0.0% | 0.0% | higher (orientation only) |
| 90 | tcp_framed | unoptimized | 1.368 | 6 % | 0.0% | 0.0% | higher (orientation only) |
| 100 | tcp_framed | unoptimized | 1.384 | 6 % | 1.6% | 0.0% | higher (orientation only) |
| overload | tcp_framed | unoptimized | 2.316 | 6 % | 1.4% | 17.6% | higher (orientation only) |
| 10 | udp_mmsg | unoptimized | 2.244 | 6 % | 0.0% | 0.0% | higher (orientation only) |
| 25 | udp_mmsg | unoptimized | 2.045 | 6 % | 0.0% | 0.0% | higher (orientation only) |
| 50 | udp_mmsg | unoptimized | 2.008 | 6 % | 0.0% | 0.0% | higher (orientation only) |
| 75 | udp_mmsg | unoptimized | 1.979 | 6 % | 0.0% | 0.0% | higher (orientation only) |
| 90 | udp_mmsg | unoptimized | 2.011 | 6 % | 0.0% | 0.0% | higher (orientation only) |
| 100 | udp_mmsg | unoptimized | 2.046 | 6 % | 0.8% | 0.0% | higher (orientation only) |
| overload | udp_mmsg | unoptimized | 3.438 | 6 % | 0.8% | 17.6% | higher (orientation only) |

## Runs not in the numbers

Listed, never hidden, never in a median.

| run | kind | reasons |
| --- | --- | --- |
| iperf_udp.offered_load=10.0.r1.5e92082a4a | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_udp.offered_load=10.0.r2.7868bc4bec | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_udp.offered_load=10.0.r3.d2e6338c59 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_udp.offered_load=10.0.r4.d2d37559c5 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_udp.offered_load=10.0.r5.e1c603d7cc | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_udp.offered_load=100.0.r1.668941cc27 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_udp.offered_load=100.0.r2.0ee029bc56 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_udp.offered_load=100.0.r3.21548828ab | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_udp.offered_load=100.0.r4.6c0cc764e7 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_udp.offered_load=100.0.r5.507da96583 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_udp.offered_load=25.0.r1.89d7696e9d | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_udp.offered_load=25.0.r2.63a61ff658 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_udp.offered_load=25.0.r3.a71a264840 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_udp.offered_load=25.0.r4.53509866b1 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_udp.offered_load=25.0.r5.f61d9bd9a9 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_udp.offered_load=50.0.r1.7813ad31db | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_udp.offered_load=50.0.r2.692d60fe06 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_udp.offered_load=50.0.r3.823261db26 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_udp.offered_load=50.0.r4.c2bad56df8 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_udp.offered_load=50.0.r5.e530781889 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_udp.offered_load=75.0.r1.a403dc33f4 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_udp.offered_load=75.0.r2.58f91e7cf8 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_udp.offered_load=75.0.r3.92481d5350 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_udp.offered_load=75.0.r4.74d7ce018c | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_udp.offered_load=75.0.r5.7e9c343fbc | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_udp.offered_load=90.0.r1.db32f23074 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_udp.offered_load=90.0.r2.cd287f39fa | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_udp.offered_load=90.0.r3.d222c56441 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_udp.offered_load=90.0.r4.e1155645b4 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_udp.offered_load=90.0.r5.1c829f5729 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_udp.offered_load=overload.r1.5c8e3491df | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_udp.offered_load=overload.r2.d6a12e13d0 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_udp.offered_load=overload.r3.6de0d64331 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_udp.offered_load=overload.r4.b2455fc8a2 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_udp.offered_load=overload.r5.79832e9428 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| tcp_framed.offered_load=10.0.r1.0b8a9e0c59 | excluded | collector_missing: req: stability unavailable (t_ms does not increase: no variance is claimed) |
| tcp_framed.offered_load=10.0.r4.93c840093c | excluded | collector_missing: req: stability unavailable (t_ms does not increase: no variance is claimed) |

## Plots

![offered_load_iops throughput](plots/offered_load_iops.throughput.svg)

Source: `plots/offered_load_iops.throughput.plot.json`.

![offered_load_iops cpu](plots/offered_load_iops.cpu.svg)

Source: `plots/offered_load_iops.cpu.plot.json`.
