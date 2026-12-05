# F-053 — the cross-check of the resident size rejects runs whose two readings differ by the kernel's own counting error

**Kind:** bug (benchmark process: a check that is tighter than the quantity it compares). **Status:** found in the owner's quick pass (`runs/suite-unoptimized-a308d7484d38-quick-par6-1`), fixed, regression ([regressions.md](regressions.md)).

`tools/verify_run.py` (`cross_check`) rejects a run record, `the run record cannot be built: the verdicts of the run disagree with the rules or the summaries`, when the largest
resident size of the peer's own series (`rss_bytes`, read from `/proc/self/statm` every 20 ms) is above the collectors' peak (`VmHWM` of `/proc/<pid>/status`, sampled from outside every 50 ms) by more than 2 % plus one page. The
rule takes the two tools for the same quantity and the collectors' peak for an upper bound of every reading. It is not: the kernel keeps the resident counts of a process per CPU and folds them in
batches, and `statm` and `status` add them up differently, so for one process at one moment the two files differ by up to the counters not yet folded (about `online CPUs x batch` pages per kind of page; the batch is `max(32, 2 x CPUs)`
pages: 2048 pages, 8 MiB, on the 32 CPUs of this host), in either direction. A short window and a small process make the 2 % small.

```
$ tools/witnesses/F-053/run.sh
the owner's rejected run (series 24522752, peak 23883776): the series reads 24522752 bytes resident, the collectors' peak is 23883776
a peak that is far too low (series 24522752, peak 8388608): the series reads 24522752 bytes resident, the collectors' peak is 8388608
$ python3 tools/witnesses/F-053/probe.py        # the kernel's side, one process: statm above VmHWM although nothing is wrong (numbers vary)
CPUs online 32; statm resident 16449536; status VmRSS 16314368, VmHWM 16314368; statm - VmHWM = 135168 bytes (33 pages)
$ python3 tools/witnesses/F-053/survey.py runs/suite-unoptimized-a308d7484d38-quick-par6-1
1098 peers with both readings; series above the collectors' peak in 240; largest excess 2727936 bytes (666 pages); rejected by 2% + 4096: 0
```

The owner's directory: 7 runs in four items (`msgsize_iops`, `noise-take-b`, `noise-take-c`, `reqresp_outstanding_mtu1500`; the message of the owner's report is from the log of `reqresp_outstanding_mtu1500`, `items/reqresp_outstanding_mtu1500/log.txt`, run `unoptimized.outstanding=512.r3.25429c5b0a`, series 24522752, peak 23883776, in the middle of its series, not at its end) were
rejected by this rule and no record was built (the survey sees only the runs that did get one: 22 % of them have the series above the peak, by up to 666 pages, 2.7 MB, and none is above 2 % plus a page). The
suite retakes a failed run once (the item is run again, `retries`): `msgsize_iops` ran its failed run again and passed (attempts 2, outcome `ran`); `reqresp_outstanding_mtu1500` was interrupted by the owner right after. Quick windows
make the rejection likelier only through the size: the processes are small (12 to 24 MiB) and 2 % of that is 0.2 to 0.5 MB, below the counters' error; at the full scale the rejection needs a process of under about 100 MiB with the same error, so it can happen there too. It is a wrong answer (a good run is refused, and the item
fails twice in a row at the rate of about one run in 85), not a legitimate rejection: the series and the collectors agree to within what the kernel can tell.

Fixed: the slack of the comparison is the 2 % plus the kernel's counting error of the host that checks the run (`verify_run.counting_error`: `online CPUs x max(32, 2 x CPUs)` pages, 8 MiB on 32 CPUs), and it is a worst case: on a host with many CPUs a peak must be more than that below the series to be called a disagreement (the test of the check makes it 1 GiB); the witness's expected output records the fixed behaviour.
