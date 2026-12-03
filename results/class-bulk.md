# Class `bulk`

Sweeps of this class only: a class has its own primary metric (`payload_gbytes_per_s`) and its own axes; the classes `reqresp`, `iops` and `bulk` never share a table cell or an axis.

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
| commit | 9ce03a2ba656, a1763310baf1 |
| runs | 35 |

## msgsize_bulk

Parameter `size`; median of `payload_gbytes_per_s` with the spread (range / median) in brackets; `*` marks a point with orientation-only runs; `-` no numbers. Full page: [msgsize_bulk.md](msgsize_bulk.md).

| size | iperf_tcp | tcp_framed | udp_mmsg | unoptimized |
| --- | --- | --- | --- | --- |
| 1MiB | - | 1.823 (1.6%)* | 0.6644 (0.7%)* | 0.7469 (0.7%)* |
| 4MiB | - | 1.779 (1.9%)* | - | - |

## msgsize_bulk_large

Parameter `size`; median of `payload_gbytes_per_s` with the spread (range / median) in brackets; `*` marks a point with orientation-only runs; `-` no numbers. Full page: [msgsize_bulk_large.md](msgsize_bulk_large.md).

| size | iperf_tcp | tcp_framed |
| --- | --- | --- |
| 4MiB | - | 1.823 (2.8%)* |
| 16MiB | - | 1.763 (3.0%)* |
| 64MiB | - | 1.712 (2.6%)* |
