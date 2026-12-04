# extras-iops

label: orientation only, profile=balanced, governor=powersave

stages: S3, S9
sections: sizes

command: `python3 tools/bench/extras.py <DATA>/runs msgsize_iops --variants unoptimized`

### `msgsize_iops` (class iops, varied `size`)

| size | variant | runs | msg/s | cpu ns / message | dgrams / message | conf B / message | retx | dup blocks | retx share | drops / message | pkts/s tx |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1KiB | unoptimized | 5 | 319034 | 11950 | - | - | - | - | - | - | - |
| 64B | unoptimized | 5 | 397181 | 11936 | - | - | - | - | - | - | - |
