# scaling

label: orientation only, profile=balanced, governor=powersave

stages: S1, S6
sections: scale

command: `python3 tools/bench/scaling.py <DATA>/runs reqresp_cores cores_iops`

### `reqresp_cores` (varied `cores`)

| cores | variant | state | runs | achieved /s (spread) | per source /s | jain (lowest) | smallest / largest over mean | cpu ns / msg | budget util (CPUs) | library recv / send thread util | first saturated | second | verdicts failed (runs) |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | tcp_framed | profile=balanced, governor=powersave | 5 | 28855 (2.5%) | 2.886e+04 | 1 (1) | 1 / 1 | 12115 | - (4) | - / - | - | - | none |
| 4 | tcp_framed | profile=balanced, governor=powersave | 5 | 86995 (3.7%) | 8.699e+04 | 1 (1) | 1 / 1 | 11975 | - (4) | - / - | - | - | none |
| 1 | udp_mmsg | profile=balanced, governor=powersave | 5 | 39194 (2.6%) | 3.919e+04 | 1 (1) | 1 / 1 | 11990 | - (4) | - / - | - | - | none |
| 4 | udp_mmsg | profile=balanced, governor=powersave | 5 | 1.1622e+05 (3.3%) | 1.162e+05 | 1 (1) | 1 / 1 | 12136 | - (4) | - / - | - | - | none |
| 1 | unoptimized | profile=balanced, governor=powersave | 5 | 48054 (3.2%) | 4.805e+04 | 1 (1) | 1 / 1 | 11837 | - (4) | - / - | - | - | none |
| 4 | unoptimized | profile=balanced, governor=powersave | 5 | 1.4302e+05 (2.8%) | 1.43e+05 | 1 (1) | 1 / 1 | 12094 | - (4) | - / - | - | - | none |

### `cores_iops` (varied `cores`)

| cores | variant | state | runs | achieved /s (spread) | per source /s | jain (lowest) | smallest / largest over mean | cpu ns / msg | budget util (CPUs) | library recv / send thread util | first saturated | second | verdicts failed (runs) |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | tcp_framed | profile=balanced, governor=powersave | 5 | 2.9555e+05 (1.3%) | 2.956e+05 | 1 (1) | 1 / 1 | 11976 | - (4) | - / - | - | - | none |
| 4 | tcp_framed | profile=balanced, governor=powersave | 5 | 6.0119e+05 (2.7%) | 6.012e+05 | 1 (1) | 1 / 1 | 12175 | - (4) | - / - | - | - | none |
| 1 | udp_mmsg | profile=balanced, governor=powersave | 5 | 4.452e+05 (2.4%) | 4.452e+05 | 1 (1) | 1 / 1 | 11961 | - (4) | - / - | - | - | none |
| 4 | udp_mmsg | profile=balanced, governor=powersave | 5 | 9.1348e+05 (1.7%) | 9.135e+05 | 1 (1) | 1 / 1 | 12091 | - (4) | - / - | - | - | none |
| 1 | unoptimized | profile=balanced, governor=powersave | 5 | 2.0156e+05 (1.6%) | 2.016e+05 | 1 (1) | 1 / 1 | 12045 | - (4) | - / - | - | - | none |
| 4 | unoptimized | profile=balanced, governor=powersave | 5 | 3.9817e+05 (3.2%) | 3.982e+05 | 1 (1) | 1 / 1 | 12081 | - (4) | - / - | - | - | none |
