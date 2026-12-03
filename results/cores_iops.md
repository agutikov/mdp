# cores_iops

Class `iops`; sweep file `tools/bench/sweeps/cores_iops.toml`; varied parameter `cores`; primary metric `messages_per_s` (msg/s).

Mode: orientation numbers included (`--orientation`). Runs: 75 in the numbers, 30 excluded, 0 not run, 0 damaged.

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
| commit | 382614a50500 |
| runs | 75 |

## Points

One row per variant and value: the median of the repeats that count, their smallest and largest, the interquartile range, and the spread by the sweep's own statistic (range / median, limit 10 %). A point with no eligible run has no numbers.

| value | variant | status | runs used / read | median | min .. max | IQR (q1 .. q3) | spread | rtt p50 us | rtt p99 us | rtt p99.9 us | cpu ns per message | commit |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | iperf_tcp | no numbers | 0 / 5 | - | - | - | - | - | - | - | - | - |
| 2 | iperf_tcp | no numbers | 0 / 5 | - | - | - | - | - | - | - | - | - |
| 4 | iperf_tcp | no numbers | 0 / 5 | - | - | - | - | - | - | - | - | - |
| 8 | iperf_tcp | no numbers | 0 / 5 | - | - | - | - | - | - | - | - | - |
| unrestricted | iperf_tcp | no numbers | 0 / 5 | - | - | - | - | - | - | - | - | - |
| 4 | original | no numbers | 0 / 5 | - | - | - | - | - | - | - | - | - |
| 1 | tcp_framed | orientation only | 5 / 5 | 336356 | 328844 .. 336997 | 336199 .. 336574 | 2.4% | - | - | - | 2550 | 382614a50500 |
| 2 | tcp_framed | orientation only | 5 / 5 | 479078 | 463377 .. 484835 | 469160 .. 479306 | 4.5% | - | - | - | 3141 | 382614a50500 |
| 4 | tcp_framed | orientation only | 5 / 5 | 488517 | 478972 .. 490990 | 486150 .. 489405 | 2.5% | - | - | - | 3097 | 382614a50500 |
| 8 | tcp_framed | orientation only | 5 / 5 | 490199 | 479060 .. 495695 | 485843 .. 492521 | 3.4% | - | - | - | 3064 | 382614a50500 |
| unrestricted | tcp_framed | orientation only | 5 / 5 | 488042 | 470831 .. 492823 | 487180 .. 491022 | 4.5% | - | - | - | 3080 | 382614a50500 |
| 1 | udp_mmsg | orientation only | 5 / 5 | 406789 | 400050 .. 407159 | 406183 .. 407104 | 1.7% | - | - | - | 2171 | 382614a50500 |
| 2 | udp_mmsg | orientation only | 5 / 5 | 710682 | 709584 .. 713876 | 710502 .. 711232 | 0.6% | - | - | - | 2030 | 382614a50500 |
| 4 | udp_mmsg | orientation only | 5 / 5 | 724395 | 722874 .. 728226 | 724197 .. 727566 | 0.7% | - | - | - | 1999 | 382614a50500 |
| 8 | udp_mmsg | orientation only | 5 / 5 | 721676 | 719409 .. 725885 | 720691 .. 723776 | 0.9% | - | - | - | 2006 | 382614a50500 |
| unrestricted | udp_mmsg | orientation only | 5 / 5 | 722779 | 711490 .. 728963 | 718527 .. 727498 | 2.4% | - | - | - | 2012 | 382614a50500 |
| 1 | unoptimized | orientation only | 5 / 5 | 189276 | 181684 .. 190731 | 185717 .. 190717 | 4.8% | - | - | - | 4915 | 382614a50500 |
| 2 | unoptimized | orientation only | 5 / 5 | 334595 | 305879 .. 337697 | 333121 .. 335373 | 9.5% | - | - | - | 5005 | 382614a50500 |
| 4 | unoptimized | orientation only | 5 / 5 | 343602 | 325906 .. 344721 | 332566 .. 344136 | 5.5% | - | - | - | 6500 | 382614a50500 |
| 8 | unoptimized | orientation only | 5 / 5 | 349296 | 348684 .. 350259 | 349062 .. 349546 | 0.5% | - | - | - | 7230 | 382614a50500 |
| unrestricted | unoptimized | orientation only | 5 / 5 | 340962 | 328235 .. 346948 | 330832 .. 341720 | 5.5% | - | - | - | 7395 | 382614a50500 |

Median, min, max and IQR are of `messages_per_s`. Every column is in `cores_iops.csv`.

## Comparison with the reference variant

Ratio of the medians of `messages_per_s` against `unoptimized` at the same value. A ratio within the measured noise bound of 1 is printed as "within noise": 6 % for class `iops`, or the larger bound of a point that `noise.json` lists as noisier than its class (the column `bound`). The bound was taken: orientation only: AC on, platform_profile performance, governor powersave (intel_pstate active, energy_performance_preference performance, no_turbo 0) on the run's CPUs 2,4,6,8; msgsize_iops and msgsize_bulk at build a1763310baf1, cores_iops and reqresp_cores at 382614a (runner and validation fixes of this stage; the library and the baselines are the same sources).

| value | variant | against | ratio | bound | spread (variant) | spread (reference) | verdict |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | tcp_framed | unoptimized | 1.777 | 6 % | 2.4% | 4.8% | higher (orientation only) |
| 2 | tcp_framed | unoptimized | 1.432 | 10 % | 4.5% | 9.5% | higher (orientation only) |
| 4 | tcp_framed | unoptimized | 1.422 | 6 % | 2.5% | 5.5% | higher (orientation only) |
| 8 | tcp_framed | unoptimized | 1.403 | 6 % | 3.4% | 0.5% | higher (orientation only) |
| unrestricted | tcp_framed | unoptimized | 1.431 | 6 % | 4.5% | 5.5% | higher (orientation only) |
| 1 | udp_mmsg | unoptimized | 2.149 | 6 % | 1.7% | 4.8% | higher (orientation only) |
| 2 | udp_mmsg | unoptimized | 2.124 | 10 % | 0.6% | 9.5% | higher (orientation only) |
| 4 | udp_mmsg | unoptimized | 2.108 | 6 % | 0.7% | 5.5% | higher (orientation only) |
| 8 | udp_mmsg | unoptimized | 2.066 | 6 % | 0.9% | 0.5% | higher (orientation only) |
| unrestricted | udp_mmsg | unoptimized | 2.120 | 6 % | 2.4% | 5.5% | higher (orientation only) |

## Runs not in the numbers

Listed, never hidden, never in a median.

| run | kind | reasons |
| --- | --- | --- |
| iperf_tcp.cores=1.r1.84af1ffe91 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.cores=1.r2.339ab37e70 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.cores=1.r3.3a59a33efe | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.cores=1.r4.9a0d28b07c | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.cores=1.r5.df2979d5f5 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.cores=2.r1.8255f30617 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.cores=2.r2.49a88434f8 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.cores=2.r3.64214c2497 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.cores=2.r4.8df4119ac6 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.cores=2.r5.280b884600 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.cores=4.r1.54cc3671ff | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.cores=4.r2.67c0050112 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.cores=4.r3.e1f4795d8e | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.cores=4.r4.eb6234f1bf | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.cores=4.r5.615415188e | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.cores=8.r1.a4cf392e3a | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.cores=8.r2.a6b1af6345 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.cores=8.r3.2b2825e88a | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.cores=8.r4.885aca1846 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.cores=8.r5.0af08a1282 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.cores=unrestricted.r1.81725f0884 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.cores=unrestricted.r2.a19d6a0f3e | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.cores=unrestricted.r3.de249a39bb | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.cores=unrestricted.r4.e060343624 | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| iperf_tcp.cores=unrestricted.r5.dab7741c4d | excluded | collector_missing: sender: stability unavailable (fewer than 3 samples in the time series); collector_missing: receiver: stability unavailable (fewer than 3 samples in the time series) |
| original.cores=4.r1.f8bb08686a | excluded | no_verdicts: the original has no summary or verdicts: packets per second only; collector_missing: no collectors are attached to the original |
| original.cores=4.r2.56d4ec3891 | excluded | no_verdicts: the original has no summary or verdicts: packets per second only; collector_missing: no collectors are attached to the original |
| original.cores=4.r3.543caf270b | excluded | no_verdicts: the original has no summary or verdicts: packets per second only; collector_missing: no collectors are attached to the original |
| original.cores=4.r4.ec8d5f803f | excluded | no_verdicts: the original has no summary or verdicts: packets per second only; collector_missing: no collectors are attached to the original |
| original.cores=4.r5.6ae35052ab | excluded | no_verdicts: the original has no summary or verdicts: packets per second only; collector_missing: no collectors are attached to the original |

## Plots

![cores_iops throughput](plots/cores_iops.throughput.svg)

Source: `plots/cores_iops.throughput.plot.json`.

![cores_iops cpu](plots/cores_iops.cpu.svg)

Source: `plots/cores_iops.cpu.plot.json`.
