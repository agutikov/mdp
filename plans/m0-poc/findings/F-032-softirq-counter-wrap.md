# F-032 — the collectors' softirq count of a run is negative when one CPU's 32-bit counter wraps inside the window

**Kind:** bug (benchmark process, `tools/collect/kernelnet.py`). **Status:** confirmed (`tools/witnesses/F-032`, canned
`/proc/softirqs` texts); found by P4-S3.

`HostWindow` reads `/proc/softirqs` at the start and at the end of a run, sums the CPUs of each line and subtracts. The kernel's
per-CPU counters are `unsigned int`; a host that has been up for days has CPUs near 2^32, and when one wraps inside a run the
sum falls: `softirq.net_rx` was -4286282729 and `softirq.total` -4286228363 in one run (`reqresp_size`, `udp_mmsg`, 1 KiB,
repeat 4), the run record failed its schema (`below the minimum 0`) and the runner marked the run `failed` ("the run record
does not validate"), losing the repeat (its rate was 450 thousand requests a second, as the others).

```
$ tools/witnesses/F-032/run.sh
softirq net_rx over the window: -4294967230 (true count 66)
```
