# reqresp_size

Class `reqresp`; sweep file `tools/bench/sweeps/reqresp_size.toml`; varied parameter `size`; primary metric `messages_per_s` (msg/s).

Mode: orientation numbers included (`--orientation`). Runs: 83 in the numbers, 1 excluded, 6 not run, 0 damaged.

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
| commit | c473e7a49c9a |
| runs | 83 |

## Points

One row per variant and value: the median of the repeats that count, their smallest and largest, the interquartile range, and the spread by the sweep's own statistic (range / median, limit 10 %). A point with no eligible run has no numbers.

| value | variant | status | runs used / read | median | min .. max | IQR (q1 .. q3) | spread | rtt p50 us | rtt p99 us | rtt p99.9 us | cpu ns per request | commit |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 64B | tcp_framed | orientation only | 5 / 5 | 439219 | 426203 .. 459409 | 437090 .. 454773 | 7.6% | 7.679 | 65.53 | 196.6 | 3453 | c473e7a49c9a |
| 512B | tcp_framed | orientation only | 4 / 5 | 360003 | 339993 .. 366969 | 350876 .. 365870 | 7.5% | 11.78 | 188.4 | 278.5 | 4399 | c473e7a49c9a |
| 1KiB | tcp_framed | orientation only | 5 / 5 | 301131 | 293488 .. 310750 | 300022 .. 310113 | 5.7% | 18.43 | 245.8 | 327.7 | 5381 | c473e7a49c9a |
| 4KiB | tcp_framed | orientation only | 5 / 5 | 138980 | 132852 .. 146506 | 135909 .. 146148 | 9.8% | 294.9 | 589.8 | 655.4 | 10837 | c473e7a49c9a |
| 16KiB | tcp_framed | orientation only | 5 / 5 | 37802 | 37114 .. 38766 | 37570 .. 37893 | 4.4% | 1180 | 1573 | 1704 | 36865 | c473e7a49c9a |
| 64KiB | tcp_framed | orientation only | 5 / 5 | 10846 | 10640 .. 10899 | 10831 .. 10898 | 2.4% | 5243 | 5767 | 7340 | 141839 | c473e7a49c9a |
| 64B | udp_mmsg | orientation only | 5 / 5 | 767777 | 751191 .. 802768 | 766793 .. 792036 | 6.7% | 61.44 | 114.7 | 163.8 | 1936 | c473e7a49c9a |
| 512B | udp_mmsg | orientation only | 5 / 5 | 573035 | 553464 .. 592243 | 571259 .. 591656 | 6.8% | 73.73 | 147.5 | 196.6 | 2844 | c473e7a49c9a |
| 1KiB | udp_mmsg | orientation only | 4 / 5 | 443485 | 431878 .. 453022 | 438867 .. 447586 | 4.8% | 118.8 | 180.2 | 204.8 | 3849 | c473e7a49c9a |
| 4KiB | udp_mmsg | orientation only | 5 / 5 | 185157 | 178969 .. 189510 | 184248 .. 188558 | 5.7% | 294.9 | 393.2 | 524.3 | 10115 | c473e7a49c9a |
| 16KiB | udp_mmsg | orientation only | 5 / 5 | 46709 | 46032 .. 47536 | 46173 .. 46786 | 3.2% | 786.4 | 1442 | 1835 | 40221 | c473e7a49c9a |
| 64B | unoptimized | orientation only | 5 / 5 | 31951 | 31199 .. 32527 | 31353 .. 32169 | 4.2% | 2359 | 2884 | 3408 | 17245 | c473e7a49c9a |
| 512B | unoptimized | orientation only | 5 / 5 | 31090 | 30735 .. 31910 | 31016 .. 31452 | 3.8% | 2359 | 2884 | 3146 | 18746 | c473e7a49c9a |
| 1KiB | unoptimized | orientation only | 5 / 5 | 30668 | 30274 .. 31085 | 30463 .. 30844 | 2.6% | 2359 | 2884 | 3408 | 20317 | c473e7a49c9a |
| 4KiB | unoptimized | orientation only | 5 / 5 | 28788 | 28616 .. 30045 | 28675 .. 29203 | 5.0% | 2359 | 3146 | 3408 | 28412 | c473e7a49c9a |
| 16KiB | unoptimized | orientation only | 5 / 5 | 28205 | 27681 .. 28595 | 28193 .. 28582 | 3.2% | 2359 | 3408 | 3932 | 63795 | c473e7a49c9a |
| 64KiB | unoptimized | orientation only | 5 / 5 | 12851 | 12393 .. 12972 | 12791 .. 12881 | 4.5% | 4719 | 7340 | 9437 | 222971 | c473e7a49c9a |

Median, min, max and IQR are of `messages_per_s`. Every column is in `reqresp_size.csv`.

## Comparison with the reference variant

Ratio of the medians of `messages_per_s` against `unoptimized` at the same value. A ratio within the measured noise bound of 1 is printed as "within noise": 6 % for class `reqresp`, or the larger bound of a point that `noise.json` lists as noisier than its class (the column `bound`). The bound was taken: orientation only: AC on, platform_profile performance, governor powersave (intel_pstate active, energy_performance_preference performance, no_turbo 0) on the run's CPUs 2,4,6,8; msgsize_iops and msgsize_bulk at build a1763310baf1, cores_iops and reqresp_cores at 382614a (runner and validation fixes of this stage; the library and the baselines are the same sources).

| value | variant | against | ratio | bound | spread (variant) | spread (reference) | verdict |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 64B | tcp_framed | unoptimized | 13.747 | 6 % | 7.6% | 4.2% | higher (orientation only) |
| 512B | tcp_framed | unoptimized | 11.580 | 6 % | 7.5% | 3.8% | higher (orientation only) |
| 1KiB | tcp_framed | unoptimized | 9.819 | 6 % | 5.7% | 2.6% | higher (orientation only) |
| 4KiB | tcp_framed | unoptimized | 4.828 | 6 % | 9.8% | 5.0% | higher (orientation only) |
| 16KiB | tcp_framed | unoptimized | 1.340 | 6 % | 4.4% | 3.2% | higher (orientation only) |
| 64KiB | tcp_framed | unoptimized | 0.844 | 6 % | 2.4% | 4.5% | lower (orientation only) |
| 64B | udp_mmsg | unoptimized | 24.030 | 6 % | 6.7% | 4.2% | higher (orientation only) |
| 512B | udp_mmsg | unoptimized | 18.432 | 6 % | 6.8% | 3.8% | higher (orientation only) |
| 1KiB | udp_mmsg | unoptimized | 14.461 | 6 % | 4.8% | 2.6% | higher (orientation only) |
| 4KiB | udp_mmsg | unoptimized | 6.432 | 6 % | 5.7% | 5.0% | higher (orientation only) |
| 16KiB | udp_mmsg | unoptimized | 1.656 | 6 % | 3.2% | 3.2% | higher (orientation only) |

## Runs not in the numbers

Listed, never hidden, never in a median.

| run | kind | reasons |
| --- | --- | --- |
| tcp_framed.size=512.r3.e776e9976e | excluded | collector_missing: req: stability unavailable (t_ms does not increase: no variance is claimed) |
| udp_mmsg.size=1024.r4.aa282289a1 | not run | failed: the run record does not validate: $.peers[0].collectors.kernel.softirq.net_rx: -4286282729 is below the minimum 0; $.peers[0].collectors.kernel.softirq.total: -4286228363 is below the minimum 0; $.peers[1].collectors.kernel.softirq.net_rx: -4286282729 is below the minimum 0 |
| udp_mmsg.size=65536.r1.64d82f2b92 | not run | failed: timeout after 70 s (duration, drain and grace): still running: resp |
| udp_mmsg.size=65536.r2.f3cc971caa | not run | failed: timeout after 70 s (duration, drain and grace): still running: resp |
| udp_mmsg.size=65536.r3.00d0823a16 | not run | failed: timeout after 70 s (duration, drain and grace): still running: resp |
| udp_mmsg.size=65536.r4.20183e9253 | not run | failed: timeout after 70 s (duration, drain and grace): still running: resp |
| udp_mmsg.size=65536.r5.b60297fe5f | not run | failed: timeout after 70 s (duration, drain and grace): still running: resp |

## Plots

![reqresp_size throughput](plots/reqresp_size.throughput.svg)

Source: `plots/reqresp_size.throughput.plot.json`.

![reqresp_size latency](plots/reqresp_size.latency.svg)

Source: `plots/reqresp_size.latency.plot.json`.

![reqresp_size cpu](plots/reqresp_size.cpu.svg)

Source: `plots/reqresp_size.cpu.plot.json`.
