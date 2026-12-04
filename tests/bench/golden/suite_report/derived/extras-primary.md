# extras-primary

label: orientation only, profile=balanced, governor=powersave

stages: S3
sections: primary

command: `python3 tools/bench/extras.py <DATA>/runs reqresp_outstanding_mtu9000 --variants unoptimized`

### `reqresp_outstanding_mtu9000` (class reqresp, varied `outstanding`)

| outstanding | variant | runs | req/s | rtt p50 us | rtt p99 us | rtt p99.9 us | cpu ns / request | dgrams / request | conf B / request | retx | dup blocks | retx share | drops / request |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | unoptimized | 5 | 2623.26 | 6099.3 | 9758.8 | 12808 | 36000 | - | - | - | - | - | - |
| 16 | unoptimized | 4 | 33815.2 | 473.16 | 757.06 | 993.64 | 36000 | - | - | - | - | - | - |
| 64 | unoptimized | 5 | 81806.2 | 195.58 | 312.93 | 410.73 | 36000 | - | - | - | - | - | - |
| 256 | unoptimized | 5 | 129589 | 123.47 | 197.55 | 259.28 | 36000 | - | - | - | - | - | - |
