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
| commit | 975e2ede86c4, 9ce03a2ba656, a1763310baf1, c473e7a49c9a |
| runs | 107 |

## blocksize_bulk

Parameter `block_size`; median of `payload_gbytes_per_s` with the spread (range / median) in brackets; `*` marks a point with orientation-only runs; `-` no numbers. Full page: [blocksize_bulk.md](blocksize_bulk.md).

| block_size | unoptimized |
| --- | --- |
| 1KiB | 0.7572 (1.2%)* |
| 4KiB | 1.795 (1.4%)* |
| 8KiB | 1.81 (1.5%)* |

## msgsize_bulk

Parameter `size`; median of `payload_gbytes_per_s` with the spread (range / median) in brackets; `*` marks a point with orientation-only runs; `-` no numbers. Full page: [msgsize_bulk.md](msgsize_bulk.md).

| size | iperf_tcp | tcp_framed | udp_mmsg | unoptimized |
| --- | --- | --- | --- | --- |
| 1MiB | - | 1.823 (1.6%)* | 0.6644 (0.7%)* | 0.7519 (2.4%)* |
| 4MiB | - | 1.779 (1.9%)* | - | - |

## msgsize_bulk_8k

Parameter `size`; median of `payload_gbytes_per_s` with the spread (range / median) in brackets; `*` marks a point with orientation-only runs; `-` no numbers. Full page: [msgsize_bulk_8k.md](msgsize_bulk_8k.md).

| size | tcp_framed | unoptimized |
| --- | --- | --- |
| 1MiB | 1.824 (0.2%)* | 1.8 (0.8%)* |
| 16MiB | 1.719 (0.6%)* | 1.691 (0.3%)* |
| 64MiB | 1.677 (0.4%)* | 1.608 (0.7%)* |
| 256MiB | 1.672 (4.0%)* | 1.62 (0.9%)* |

## msgsize_bulk_large

Parameter `size`; median of `payload_gbytes_per_s` with the spread (range / median) in brackets; `*` marks a point with orientation-only runs; `-` no numbers. Full page: [msgsize_bulk_large.md](msgsize_bulk_large.md).

| size | iperf_tcp | tcp_framed | unoptimized |
| --- | --- | --- | --- |
| 4MiB | - | 1.823 (2.8%)* | 1.736 (1.2%)* |
| 16MiB | - | 1.763 (3.0%)* | 1.681 (0.5%)* |
| 64MiB | - | 1.712 (2.6%)* | 1.603 (1.0%)* |
