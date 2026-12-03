# Class `iops`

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
| runs | 12 |

## cores_iops

Parameter `cores`; median of `messages_per_s` with the spread (range / median) in brackets; `*` marks a point with orientation-only runs; `-` no numbers. Full page: [cores_iops.md](cores_iops.md).

| cores | original | unoptimized |
| --- | --- | --- |
| 1 | - | 254778 (4.2%) |
| 2 | - | 436784 (3.4%) |
| 4 | - | 778514 (4.2%) |
| unrestricted | - | 840708 (3.8%) |
