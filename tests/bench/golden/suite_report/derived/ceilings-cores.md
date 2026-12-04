# ceilings-cores

label: orientation only, profile=balanced, governor=powersave

stages: S1
sections: ceilings, scale

command: `python3 tools/bench/ceilings.py <DATA>/runs cores_iops --variants tcp_framed,udp_mmsg,iperf_tcp`

### `cores_iops` (class iops, varied `cores`; rate is msg/s)

| cores | variant | runs counted / read | median | min .. max | spread (range / median) | cpu ns per message | GB/s payload (median) |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | tcp_framed | 5 / 5 | 295552 | 294707 .. 298691 | 1.3 % | 1.198e+04 | 0.07566 |
| 1 | udp_mmsg | 5 / 5 | 445200 | 441074 .. 451604 | 2.4 % | 1.196e+04 | 0.114 |
| 4 | tcp_framed | 5 / 5 | 601187 | 594682 .. 610986 | 2.7 % | 1.217e+04 | 0.1539 |
| 4 | udp_mmsg | 5 / 5 | 913482 | 900558 .. 916312 | 1.7 % | 1.209e+04 | 0.2339 |
