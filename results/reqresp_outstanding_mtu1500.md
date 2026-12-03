# reqresp_outstanding_mtu1500

Class `reqresp`; sweep file `tools/bench/sweeps/reqresp_outstanding_mtu1500.toml`; varied parameter `outstanding`; primary metric `messages_per_s` (msg/s).

Mode: orientation numbers included (`--orientation`). Runs: 174 in the numbers, 15 excluded, 6 not run, 0 damaged.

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
| commit | 213877bb54f7, c473e7a49c9a |
| runs | 174 |

## Points

One row per variant and value: the median of the repeats that count, their smallest and largest, the interquartile range, and the spread by the sweep's own statistic (range / median, limit 10 %). A point with no eligible run has no numbers.

| value | variant | status | runs used / read | median | min .. max | IQR (q1 .. q3) | spread | rtt p50 us | rtt p99 us | rtt p99.9 us | cpu ns per request | commit |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | tcp_framed | orientation only | 5 / 5 | 59136 | 58649 .. 62564 | 58941 .. 61454 | 6.6% | 15.36 | 20.48 | 73.73 | 15166 | 213877bb54f7, c473e7a49c9a |
| 2 | tcp_framed | orientation only | 5 / 5 | 81583 | 80269 .. 84550 | 81525 .. 84549 | 5.2% | 20.48 | 26.62 | 106.5 | 13363 | 213877bb54f7, c473e7a49c9a |
| 4 | tcp_framed | orientation only | 5 / 5 | 98800 | 96218 .. 101717 | 97951 .. 100218 | 5.6% | 28.67 | 45.05 | 163.8 | 12411 | 213877bb54f7, c473e7a49c9a |
| 8 | tcp_framed | orientation only | 5 / 5 | 114784 | 108343 .. 115405 | 110219 .. 115092 | 6.2% | 45.05 | 81.92 | 229.4 | 11447 | 213877bb54f7, c473e7a49c9a |
| 16 | tcp_framed | orientation only | 4 / 5 | 118584 | 114369 .. 125173 | 114385 .. 123377 | 9.1% | 81.92 | 172.0 | 327.7 | 11183 | 213877bb54f7, c473e7a49c9a |
| 32 | tcp_framed | orientation only | 5 / 5 | 132086 | 117574 .. 133105 | 128692 .. 132269 | 11.8% | 163.8 | 327.7 | 426.0 | 10799 | 213877bb54f7, c473e7a49c9a |
| 64 | tcp_framed | orientation only | 5 / 5 | 144096 | 130280 .. 148368 | 130289 .. 146220 | 12.6% | 262.1 | 589.8 | 655.4 | 10700 | 213877bb54f7, c473e7a49c9a |
| 128 | tcp_framed | orientation only | 5 / 5 | 140825 | 132892 .. 144460 | 133289 .. 142507 | 8.2% | 524.3 | 1180 | 1180 | 10552 | 213877bb54f7, c473e7a49c9a |
| 256 | tcp_framed | orientation only | 5 / 5 | 139298 | 136281 .. 144142 | 137253 .. 142391 | 5.6% | 1180 | 1573 | 1966 | 10643 | 213877bb54f7, c473e7a49c9a |
| 512 | tcp_framed | orientation only | 5 / 5 | 147480 | 146240 .. 151131 | 146516 .. 150825 | 3.3% | 2097 | 2621 | 3146 | 10785 | 213877bb54f7, c473e7a49c9a |
| 1024 | tcp_framed | orientation only | 5 / 5 | 150673 | 150156 .. 156377 | 150656 .. 155748 | 4.1% | 3932 | 5243 | 7340 | 10795 | 213877bb54f7, c473e7a49c9a |
| 2048 | tcp_framed | orientation only | 5 / 5 | 155848 | 153569 .. 160352 | 154910 .. 159656 | 4.4% | 7864 | 9437 | 12491 | 10273 | 213877bb54f7, c473e7a49c9a |
| 4096 | tcp_framed | no numbers | 0 / 5 | - | - | - | - | - | - | - | - | - |
| 1 | udp_mmsg | orientation only | 5 / 5 | 54098 | 50882 .. 55952 | 52637 .. 55351 | 9.4% | 16.38 | 24.57 | 61.44 | 20699 | 213877bb54f7, c473e7a49c9a |
| 2 | udp_mmsg | orientation only | 5 / 5 | 97385 | 96681 .. 101621 | 97065 .. 99849 | 5.1% | 18.43 | 24.57 | 36.86 | 17585 | 213877bb54f7, c473e7a49c9a |
| 4 | udp_mmsg | orientation only | 5 / 5 | 102582 | 100070 .. 108228 | 102318 .. 107594 | 8.0% | 36.86 | 45.05 | 65.53 | 16754 | 213877bb54f7, c473e7a49c9a |
| 8 | udp_mmsg | orientation only | 5 / 5 | 106352 | 104532 .. 111715 | 105804 .. 110606 | 6.8% | 73.73 | 98.3 | 122.9 | 16120 | 213877bb54f7, c473e7a49c9a |
| 16 | udp_mmsg | orientation only | 5 / 5 | 111370 | 105571 .. 114166 | 110517 .. 114119 | 7.7% | 131.1 | 196.6 | 213.0 | 15472 | 213877bb54f7, c473e7a49c9a |
| 32 | udp_mmsg | orientation only | 5 / 5 | 112598 | 109725 .. 117321 | 112462 .. 117124 | 6.7% | 180.2 | 294.9 | 360.4 | 15311 | 213877bb54f7, c473e7a49c9a |
| 64 | udp_mmsg | orientation only | 5 / 5 | 117098 | 110802 .. 117762 | 112695 .. 117411 | 5.9% | 327.7 | 589.8 | 589.8 | 14683 | 213877bb54f7, c473e7a49c9a |
| 128 | udp_mmsg | orientation only | 5 / 5 | 117295 | 111580 .. 119030 | 112623 .. 118098 | 6.4% | 720.9 | 1180 | 1180 | 14620 | 213877bb54f7, c473e7a49c9a |
| 256 | udp_mmsg | orientation only | 5 / 5 | 113551 | 112862 .. 118640 | 113396 .. 118416 | 5.1% | 1835 | 2359 | 2621 | 15058 | 213877bb54f7, c473e7a49c9a |
| 512 | udp_mmsg | orientation only | 5 / 5 | 115951 | 112897 .. 119545 | 114511 .. 116528 | 5.7% | 3932 | 4719 | 5243 | 14744 | 213877bb54f7, c473e7a49c9a |
| 1024 | udp_mmsg | no numbers | 0 / 4 | - | - | - | - | - | - | - | - | - |
| 2048 | udp_mmsg | no numbers | 0 / 5 | - | - | - | - | - | - | - | - | - |
| 1 | unoptimized | orientation only | 5 / 5 | 699.9 | 685.2 .. 706.9 | 687.9 .. 706.7 | 3.1% | 1180 | 2359 | 2621 | 263433 | 213877bb54f7, c473e7a49c9a |
| 2 | unoptimized | orientation only | 5 / 5 | 1350 | 1330 .. 1358 | 1344 .. 1357 | 2.0% | 1180 | 2359 | 2621 | 174702 | 213877bb54f7, c473e7a49c9a |
| 4 | unoptimized | orientation only | 5 / 5 | 2568 | 2515 .. 2574 | 2539 .. 2572 | 2.3% | 1311 | 2621 | 2621 | 119141 | 213877bb54f7, c473e7a49c9a |
| 8 | unoptimized | orientation only | 5 / 5 | 4773 | 4718 .. 4807 | 4764 .. 4797 | 1.9% | 1311 | 2621 | 2884 | 80587 | 213877bb54f7, c473e7a49c9a |
| 16 | unoptimized | orientation only | 5 / 5 | 8915 | 8801 .. 9091 | 8813 .. 9017 | 3.2% | 1573 | 2884 | 3146 | 56933 | 213877bb54f7, c473e7a49c9a |
| 32 | unoptimized | orientation only | 5 / 5 | 16772 | 16327 .. 17176 | 16363 .. 16783 | 5.1% | 1704 | 2884 | 3408 | 44341 | 213877bb54f7, c473e7a49c9a |
| 64 | unoptimized | orientation only | 5 / 5 | 31688 | 31321 .. 33243 | 31509 .. 32175 | 6.1% | 1835 | 3408 | 3670 | 37349 | 213877bb54f7, c473e7a49c9a |
| 128 | unoptimized | orientation only | 5 / 5 | 65073 | 61207 .. 65316 | 62793 .. 65258 | 6.3% | 1966 | 3408 | 3932 | 31818 | 213877bb54f7, c473e7a49c9a |
| 256 | unoptimized | orientation only | 5 / 5 | 74902 | 62608 .. 78694 | 74348 .. 77480 | 21.5% | 3146 | 5767 | 6816 | 32070 | 213877bb54f7, c473e7a49c9a |
| 512 | unoptimized | orientation only | 5 / 5 | 89665 | 88001 .. 94372 | 88774 .. 92686 | 7.1% | 5243 | 9437 | 10486 | 31518 | 213877bb54f7, c473e7a49c9a |
| 1024 | unoptimized | orientation only | 5 / 5 | 93032 | 91383 .. 99015 | 93005 .. 98102 | 8.2% | 9437 | 15729 | 18874 | 31565 | 213877bb54f7, c473e7a49c9a |
| 2048 | unoptimized | orientation only | 5 / 5 | 88542 | 83001 .. 94898 | 87903 .. 93632 | 13.4% | 12583 | 218104 | 234881 | 33521 | 213877bb54f7, c473e7a49c9a |
| 4096 | unoptimized | orientation only | 5 / 5 | 66665 | 57606 .. 71717 | 60268 .. 68542 | 21.2% | 18874 | 738198 | 939524 | 35547 | 213877bb54f7, c473e7a49c9a |

Median, min, max and IQR are of `messages_per_s`. Every column is in `reqresp_outstanding_mtu1500.csv`.

## Comparison with the reference variant

Ratio of the medians of `messages_per_s` against `unoptimized` at the same value. A ratio within the measured noise bound of 1 is printed as "within noise": 6 % for class `reqresp`, or the larger bound of a point that `noise.json` lists as noisier than its class (the column `bound`). The bound was taken: orientation only: AC on, platform_profile performance, governor powersave (intel_pstate active, energy_performance_preference performance, no_turbo 0) on the run's CPUs 2,4,6,8; msgsize_iops and msgsize_bulk at build a1763310baf1, cores_iops and reqresp_cores at 382614a (runner and validation fixes of this stage; the library and the baselines are the same sources).

| value | variant | against | ratio | bound | spread (variant) | spread (reference) | verdict |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | tcp_framed | unoptimized | 84.497 | 6 % | 6.6% | 3.1% | higher (orientation only) |
| 2 | tcp_framed | unoptimized | 60.430 | 6 % | 5.2% | 2.0% | higher (orientation only) |
| 4 | tcp_framed | unoptimized | 38.476 | 6 % | 5.6% | 2.3% | higher (orientation only) |
| 8 | tcp_framed | unoptimized | 24.047 | 6 % | 6.2% | 1.9% | higher (orientation only) |
| 16 | tcp_framed | unoptimized | 13.301 | 6 % | 9.1% | 3.2% | higher (orientation only) |
| 32 | tcp_framed | unoptimized | 7.875 | 6 % | 11.8% | 5.1% | higher (orientation only) |
| 64 | tcp_framed | unoptimized | 4.547 | 6 % | 12.6% | 6.1% | higher (orientation only) |
| 128 | tcp_framed | unoptimized | 2.164 | 6 % | 8.2% | 6.3% | higher (orientation only) |
| 256 | tcp_framed | unoptimized | 1.860 | 6 % | 5.6% | 21.5% | higher (orientation only) |
| 512 | tcp_framed | unoptimized | 1.645 | 6 % | 3.3% | 7.1% | higher (orientation only) |
| 1024 | tcp_framed | unoptimized | 1.620 | 6 % | 4.1% | 8.2% | higher (orientation only) |
| 2048 | tcp_framed | unoptimized | 1.760 | 6 % | 4.4% | 13.4% | higher (orientation only) |
| 1 | udp_mmsg | unoptimized | 77.298 | 6 % | 9.4% | 3.1% | higher (orientation only) |
| 2 | udp_mmsg | unoptimized | 72.134 | 6 % | 5.1% | 2.0% | higher (orientation only) |
| 4 | udp_mmsg | unoptimized | 39.949 | 6 % | 8.0% | 2.3% | higher (orientation only) |
| 8 | udp_mmsg | unoptimized | 22.280 | 6 % | 6.8% | 1.9% | higher (orientation only) |
| 16 | udp_mmsg | unoptimized | 12.492 | 6 % | 7.7% | 3.2% | higher (orientation only) |
| 32 | udp_mmsg | unoptimized | 6.714 | 6 % | 6.7% | 5.1% | higher (orientation only) |
| 64 | udp_mmsg | unoptimized | 3.695 | 6 % | 5.9% | 6.1% | higher (orientation only) |
| 128 | udp_mmsg | unoptimized | 1.803 | 6 % | 6.4% | 6.3% | higher (orientation only) |
| 256 | udp_mmsg | unoptimized | 1.516 | 6 % | 5.1% | 21.5% | higher (orientation only) |
| 512 | udp_mmsg | unoptimized | 1.293 | 6 % | 5.7% | 7.1% | higher (orientation only) |

## Runs not in the numbers

Listed, never hidden, never in a median.

| run | kind | reasons |
| --- | --- | --- |
| tcp_framed.outstanding=16.r3.0f49b08294 | excluded | collector_missing: resp: stability unavailable (t_ms does not increase: no variance is claimed) |
| tcp_framed.outstanding=4096.r1.90eec150e1 | excluded | verdict_failed: bounded_memory |
| tcp_framed.outstanding=4096.r2.901d3e0fed | excluded | verdict_failed: bounded_memory |
| tcp_framed.outstanding=4096.r3.a2f06e8c5c | excluded | verdict_failed: bounded_memory |
| tcp_framed.outstanding=4096.r4.5932c29745 | excluded | verdict_failed: bounded_memory |
| tcp_framed.outstanding=4096.r5.9988977a7f | excluded | verdict_failed: bounded_memory |
| udp_mmsg.outstanding=1024.r1.e42cae5a67 | excluded | verdict_failed: unique_delivery, loss_accounting, bounded_memory, eventual_completion |
| udp_mmsg.outstanding=1024.r2.45f4a2d9a2 | not run | failed: timeout after 70 s (duration, drain and grace): still running: resp |
| udp_mmsg.outstanding=1024.r3.92d63258ee | excluded | verdict_failed: unique_delivery, loss_accounting, bounded_memory, eventual_completion; collector_missing: req: stability unavailable (t_ms does not increase: no variance is claimed) |
| udp_mmsg.outstanding=1024.r4.6c4b4c6a5a | excluded | verdict_failed: unique_delivery, loss_accounting, bounded_memory, eventual_completion |
| udp_mmsg.outstanding=1024.r5.289dc6226c | excluded | verdict_failed: unique_delivery, loss_accounting, bounded_memory, eventual_completion |
| udp_mmsg.outstanding=2048.r1.f017f17d1b | excluded | verdict_failed: unique_delivery, loss_accounting, bounded_memory, eventual_completion |
| udp_mmsg.outstanding=2048.r2.fff760b1f3 | excluded | verdict_failed: unique_delivery, loss_accounting, bounded_memory, eventual_completion |
| udp_mmsg.outstanding=2048.r3.7ac8936042 | excluded | verdict_failed: unique_delivery, loss_accounting, bounded_memory, eventual_completion |
| udp_mmsg.outstanding=2048.r4.abed1b37ab | excluded | verdict_failed: unique_delivery, loss_accounting, bounded_memory, eventual_completion; collector_missing: req: stability unavailable (t_ms does not increase: no variance is claimed) |
| udp_mmsg.outstanding=2048.r5.981bf80a12 | excluded | verdict_failed: unique_delivery, loss_accounting, bounded_memory, eventual_completion |
| udp_mmsg.outstanding=4096.r1.195438dfa1 | not run | failed: timeout after 70 s (duration, drain and grace): still running: resp |
| udp_mmsg.outstanding=4096.r2.057e6cb71e | not run | failed: timeout after 70 s (duration, drain and grace): still running: resp |
| udp_mmsg.outstanding=4096.r3.98d71ac902 | not run | failed: timeout after 70 s (duration, drain and grace): still running: resp |
| udp_mmsg.outstanding=4096.r4.7057a4b87e | not run | failed: timeout after 70 s (duration, drain and grace): still running: resp |
| udp_mmsg.outstanding=4096.r5.1119e1fb90 | not run | failed: timeout after 70 s (duration, drain and grace): still running: resp |

## Plots

![reqresp_outstanding_mtu1500 throughput](plots/reqresp_outstanding_mtu1500.throughput.svg)

Source: `plots/reqresp_outstanding_mtu1500.throughput.plot.json`.

![reqresp_outstanding_mtu1500 latency](plots/reqresp_outstanding_mtu1500.latency.svg)

Source: `plots/reqresp_outstanding_mtu1500.latency.plot.json`.

![reqresp_outstanding_mtu1500 cpu](plots/reqresp_outstanding_mtu1500.cpu.svg)

Source: `plots/reqresp_outstanding_mtu1500.cpu.plot.json`.
