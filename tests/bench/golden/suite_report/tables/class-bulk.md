# Class `bulk`

Sweeps of this class only: a class has its own primary metric (`payload_gbytes_per_s`) and its own axes; the classes `reqresp`, `iops` and `bulk` never share a table cell or an axis.

> **ORIENTATION ONLY: at least one run in the numbers below was taken off mains power or outside the performance profile, or with the --quick override. These are not results.**

## Environment fingerprint

What the runs in the numbers ran on.

| field | value |
| --- | --- |
| kernel | 6.0.0-fixture |
| cpu | Synthetic CPU, 8 logical |
| governor | powersave x8 |
| power | profile balanced, mains on |
| build | release O3 |
| interfaces | lo mtu 65536 |
| label | orientation only: profile=balanced, ac=True, governor=powersave |
| commit | 0123456789ab, fedcba987654 |
| runs | 15 |

## msgsize_bulk

Parameter `size`; median of `payload_gbytes_per_s` with the spread (range / median) in brackets; `*` marks a point with orientation-only runs; `-` no numbers. Full page: [msgsize_bulk.md](msgsize_bulk.md).

| size | tcp_framed | udp_mmsg | unoptimized |
| --- | --- | --- | --- |
| 1MiB | 1.857 (2.5%)* | 0.6883 (3.1%)* | 0.7773 (1.3%)* |
