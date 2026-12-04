# ceilings-bulk

label: orientation only, profile=balanced, governor=powersave

stages: S1, S2
sections: ceilings

command: `python3 tools/bench/ceilings.py <DATA>/runs msgsize_bulk --variants tcp_framed,udp_mmsg,iperf_tcp`

### `msgsize_bulk` (class bulk, varied `size`; rate is GB/s payload)

| size | variant | runs counted / read | median | min .. max | spread (range / median) | cpu ns per byte | GB/s payload (median) |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 1MiB | tcp_framed | 5 / 5 | 1.85735 | 1.84971 .. 1.89605 | 2.5 % | 0.01137 | 1.857 |
| 1MiB | udp_mmsg | 5 / 5 | 0.6883 | 0.680596 .. 0.70172 | 3.1 % | 0.01134 | 0.6883 |
