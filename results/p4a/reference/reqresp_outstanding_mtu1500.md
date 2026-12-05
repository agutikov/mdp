# reqresp_outstanding_mtu1500

Class `reqresp`; sweep file `tools/bench/sweeps/reqresp_outstanding_mtu1500.toml`; varied parameter `outstanding`; primary metric `messages_per_s` (msg/s).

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
| commit | 5ad1091fd181 |
| runs | 65 |

## Points

One row per variant and value: the median of the repeats that count, their smallest and largest, the interquartile range, and the spread by the sweep's own statistic (range / median, limit 10 %). A point with no eligible run has no numbers.

| value | variant | status | runs used / read | median | min .. max | IQR (q1 .. q3) | spread | rtt p50 us | rtt p99 us | rtt p99.9 us | cpu ns per request | commit |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | unoptimized | orientation only | 5 / 5 | 704.9 | 693.6 .. 708.0 | 698.1 .. 705.0 | 2.0% | 1180 | 2359 | 2359 | 269142 | 5ad1091fd181 |
| 2 | unoptimized | orientation only | 5 / 5 | 1351 | 1328 .. 1360 | 1338 .. 1354 | 2.4% | 1180 | 2359 | 2621 | 186277 | 5ad1091fd181 |
| 4 | unoptimized | orientation only | 5 / 5 | 2572 | 2513 .. 2587 | 2519 .. 2575 | 2.9% | 1311 | 2621 | 2621 | 124656 | 5ad1091fd181 |
| 8 | unoptimized | orientation only | 5 / 5 | 4694 | 4676 .. 4785 | 4689 .. 4712 | 2.3% | 1442 | 2621 | 2884 | 83497 | 5ad1091fd181 |
| 16 | unoptimized | orientation only | 5 / 5 | 8820 | 8784 .. 8976 | 8797 .. 8908 | 2.2% | 1573 | 2884 | 2884 | 58374 | 5ad1091fd181 |
| 32 | unoptimized | orientation only | 5 / 5 | 16420 | 16159 .. 16608 | 16301 .. 16570 | 2.7% | 1835 | 2884 | 3408 | 45007 | 5ad1091fd181 |
| 64 | unoptimized | orientation only | 5 / 5 | 30821 | 30701 .. 31487 | 30713 .. 30921 | 2.6% | 1835 | 3408 | 3670 | 36984 | 5ad1091fd181 |
| 128 | unoptimized | orientation only | 5 / 5 | 65730 | 63273 .. 65869 | 65434 .. 65859 | 4.0% | 1835 | 3408 | 3932 | 31371 | 5ad1091fd181 |
| 256 | unoptimized | orientation only | 5 / 5 | 77460 | 76522 .. 78798 | 76542 .. 78782 | 2.9% | 3146 | 5243 | 6291 | 30907 | 5ad1091fd181 |
| 512 | unoptimized | orientation only | 5 / 5 | 92315 | 90964 .. 94759 | 91583 .. 94254 | 4.1% | 5243 | 8389 | 10486 | 30635 | 5ad1091fd181 |
| 1024 | unoptimized | orientation only | 5 / 5 | 96603 | 95078 .. 98714 | 95509 .. 98683 | 3.8% | 9437 | 14680 | 16777 | 30973 | 5ad1091fd181 |
| 2048 | unoptimized | orientation only | 5 / 5 | 90913 | 90205 .. 94480 | 90891 .. 93594 | 4.7% | 13631 | 218104 | 436208 | 32856 | 5ad1091fd181 |
| 4096 | unoptimized | orientation only | 5 / 5 | 69732 | 67996 .. 75329 | 68368 .. 75026 | 10.5% | 18874 | 671089 | 939524 | 34460 | 5ad1091fd181 |

Median, min, max and IQR are of `messages_per_s`. Every column is in `reqresp_outstanding_mtu1500.csv`.

## Comparison with the reference variant

No variant has numbers beside a reference at the same value.

## Runs not in the numbers

None: every run read is in the numbers.

## Plots

![reqresp_outstanding_mtu1500 throughput](plots/reqresp_outstanding_mtu1500.throughput.svg)

Source: `plots/reqresp_outstanding_mtu1500.throughput.plot.json`.

![reqresp_outstanding_mtu1500 latency](plots/reqresp_outstanding_mtu1500.latency.svg)

Source: `plots/reqresp_outstanding_mtu1500.latency.plot.json`.

![reqresp_outstanding_mtu1500 cpu](plots/reqresp_outstanding_mtu1500.cpu.svg)

Source: `plots/reqresp_outstanding_mtu1500.cpu.plot.json`.
