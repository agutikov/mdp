# scaling-state

label: orientation only, profile=balanced, governor=powersave

stages: S6
sections: scale

command: `python3 tools/bench/scaling.py <DATA>/runs reqresp_cores cores_iops --state`

### `reqresp_cores` (varied `cores`), peer table and confirmation state of the responder(s)

| cores | variant | state | runs | peers listed at the end / at most | pending confirmations at most / at the end | rss peak MiB | confirmation datagrams / message | confirmation bytes / msg | rx_queue_full | kernel drops / msg | peers evicted |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | unoptimized | profile=balanced, governor=powersave | 5 | 0 / - | - / - | - | - | - | - | - | - |
| 4 | unoptimized | profile=balanced, governor=powersave | 5 | 0 / - | - / - | - | - | - | - | - | - |

### `cores_iops` (varied `cores`), peer table and confirmation state of the responder(s)

| cores | variant | state | runs | peers listed at the end / at most | pending confirmations at most / at the end | rss peak MiB | confirmation datagrams / message | confirmation bytes / msg | rx_queue_full | kernel drops / msg | peers evicted |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | unoptimized | profile=balanced, governor=powersave | 5 | 0 / - | - / - | - | - | - | - | - | - |
| 4 | unoptimized | profile=balanced, governor=powersave | 5 | 0 / - | - / - | - | - | - | - | - | - |
