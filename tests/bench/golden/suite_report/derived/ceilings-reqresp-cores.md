# ceilings-reqresp-cores

label: orientation only, profile=balanced, governor=powersave

stages: S1
sections: ceilings, scale

command: `python3 tools/bench/ceilings.py <DATA>/runs reqresp_cores --variants tcp_framed,udp_mmsg`

### `reqresp_cores` (class reqresp, varied `cores`; rate is msg/s)

| cores | variant | runs counted / read | median | min .. max | spread (range / median) | cpu ns per message | GB/s payload (median) |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | tcp_framed | 5 / 5 | 28855.1 | 28188.5 .. 28902 | 2.5 % | 1.212e+04 | 0.1182 |
| 1 | udp_mmsg | 5 / 5 | 39193.5 | 38526.9 .. 39531.1 | 2.6 % | 1.199e+04 | 0.1605 |
| 4 | tcp_framed | 5 / 5 | 86994.6 | 83885.5 .. 87061.3 | 3.7 % | 1.197e+04 | 0.3563 |
| 4 | udp_mmsg | 5 / 5 | 116216 | 115057 .. 118918 | 3.3 % | 1.214e+04 | 0.476 |
