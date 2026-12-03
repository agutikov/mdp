# Class `reqresp`

Sweeps of this class only: a class has its own primary metric (`messages_per_s`) and its own axes; the classes `reqresp`, `iops` and `bulk` never share a table cell or an axis.

## Environment fingerprint

What the runs in the numbers ran on.

| field | value |
| --- | --- |
| kernel | 6.0.0-fixture |
| cpu | Synthetic CPU, 8 logical |
| governor | performance x8 |
| power | profile performance, mains on |
| build | release O3 |
| interfaces | lo mtu 65536 |
| label | synthetic fixture record: not a measurement |
| commit | 0123456789ab |
| runs | 78 |

## reqresp_loss

Parameter `loss`; median of `messages_per_s` with the spread (range / median) in brackets; `*` marks a point with orientation-only runs; `-` no numbers. Full page: [reqresp_loss.md](reqresp_loss.md).

| loss | tcp_framed | unoptimized |
| --- | --- | --- |
| 0 | 46966 (7.3%) | 30145 (3.6%) |
| 0.1 | 45256 (0.7%) | 29407 (3.4%) |
| 1 | 34947 (6.0%) | 21025 (6.3%) |
| 5 | 14328 (4.1%) | 9158 (5.3%) |

## reqresp_outstanding_mtu9000

Parameter `outstanding`; median of `messages_per_s` with the spread (range / median) in brackets; `*` marks a point with orientation-only runs; `-` no numbers. Full page: [reqresp_outstanding_mtu9000.md](reqresp_outstanding_mtu9000.md).

| outstanding | tcp_framed | udp_mmsg | unoptimized |
| --- | --- | --- | --- |
| 1 | 13381 (5.4%) | 14376 (5.2%) | 1911 (4.1%) |
| 16 | 68773 (4.2%) | 87259 (2.7%) | 21278 (5.0%) |
| 256 | 94411 (3.9%) | - | 54041 (5.1%) |

## reqresp_rtt

Parameter `rtt`; median of `messages_per_s` with the spread (range / median) in brackets; `*` marks a point with orientation-only runs; `-` no numbers. Full page: [reqresp_rtt.md](reqresp_rtt.md).

| rtt | tcp_framed | unoptimized |
| --- | --- | --- |
| native | 250747 (4.7%) | 243256 (0.2%) |
| 0.001 | 14258 (3.3%) | 13800 (4.2%) |
| 0.01 | 1498 (4.4%) | 1415 (5.4%) |
