# ceilings-iops

label: orientation only, profile=balanced, governor=powersave

stages: S1, S2
sections: ceilings

command: `python3 tools/bench/ceilings.py <DATA>/runs msgsize_iops --variants tcp_framed,udp_mmsg,udp_raw,iperf_tcp,iperf_udp`

### `msgsize_iops` (class iops, varied `size`; rate is msg/s)

| size | variant | runs counted / read | median | min .. max | spread (range / median) | cpu ns per message | GB/s payload (median) |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 1KiB | tcp_framed | 5 / 5 | 480917 | 471544 .. 483464 | 2.5 % | 1.194e+04 | 0.4925 |
| 1KiB | udp_mmsg | 5 / 5 | 717642 | 706729 .. 733829 | 3.8 % | 1.204e+04 | 0.7349 |
| 64B | tcp_framed | 5 / 5 | 595404 | 591462 .. 611430 | 3.4 % | 1.19e+04 | 0.03811 |
| 64B | udp_mmsg | 5 / 5 | 900907 | 890787 .. 910598 | 2.2 % | 1.204e+04 | 0.05766 |
