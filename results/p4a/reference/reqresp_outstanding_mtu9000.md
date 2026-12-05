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
| commit | 5ad1091fd181 |
| runs | 65 |

## Points

One row per variant and value: the median of the repeats that count, their smallest and largest, the interquartile range, and the spread by the sweep's own statistic (range / median, limit 10 %). A point with no eligible run has no numbers.

| value | variant | status | runs used / read | median | min .. max | IQR (q1 .. q3) | spread | rtt p50 us | rtt p99 us | rtt p99.9 us | cpu ns per request | commit |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | unoptimized | orientation only | 5 / 5 | 743.4 | 733.4 .. 750.5 | 739.1 .. 745.5 | 2.3% | 1180 | 2359 | 2359 | 226557 | 5ad1091fd181 |
| 2 | unoptimized | orientation only | 5 / 5 | 1408 | 1403 .. 1433 | 1408 .. 1422 | 2.2% | 1180 | 2359 | 2579 | 150946 | 5ad1091fd181 |
| 4 | unoptimized | orientation only | 5 / 5 | 2658 | 2616 .. 2726 | 2621 .. 2679 | 4.1% | 1180 | 2359 | 2621 | 103194 | 5ad1091fd181 |
| 8 | unoptimized | orientation only | 5 / 5 | 4876 | 4773 .. 4911 | 4795 .. 4898 | 2.8% | 1311 | 2621 | 2621 | 70353 | 5ad1091fd181 |
| 16 | unoptimized | orientation only | 5 / 5 | 8716 | 8633 .. 8820 | 8688 .. 8735 | 2.1% | 2359 | 2621 | 2884 | 48584 | 5ad1091fd181 |
| 32 | unoptimized | orientation only | 5 / 5 | 15906 | 15661 .. 15965 | 15745 .. 15943 | 1.9% | 2359 | 2884 | 3146 | 35897 | 5ad1091fd181 |
| 64 | unoptimized | orientation only | 5 / 5 | 28810 | 28493 .. 29143 | 28712 .. 28886 | 2.3% | 2621 | 3146 | 3408 | 28672 | 5ad1091fd181 |
| 128 | unoptimized | orientation only | 5 / 5 | 55044 | 54490 .. 55860 | 54899 .. 55165 | 2.5% | 2621 | 3408 | 3670 | 22893 | 5ad1091fd181 |
| 256 | unoptimized | orientation only | 5 / 5 | 94446 | 93000 .. 95292 | 93615 .. 94959 | 2.4% | 2884 | 3932 | 4194 | 20312 | 5ad1091fd181 |
| 512 | unoptimized | orientation only | 5 / 5 | 129177 | 125995 .. 129565 | 128263 .. 129487 | 2.8% | 3670 | 5767 | 6291 | 19775 | 5ad1091fd181 |
| 1024 | unoptimized | orientation only | 5 / 5 | 142688 | 139528 .. 143878 | 142071 .. 143101 | 3.0% | 6816 | 9437 | 11534 | 19729 | 5ad1091fd181 |
| 2048 | unoptimized | orientation only | 5 / 5 | 143077 | 140004 .. 143917 | 141758 .. 143376 | 2.7% | 13631 | 18874 | 18874 | 19979 | 5ad1091fd181 |
| 4096 | unoptimized | orientation only | 5 / 5 | 141768 | 136936 .. 142518 | 139714 .. 141807 | 3.9% | 29360 | 33554 | 37749 | 20039 | 5ad1091fd181 |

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
