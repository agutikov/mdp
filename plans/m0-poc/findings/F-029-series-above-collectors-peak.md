# F-029 — a run's record cannot be built: the sender's series reads more resident memory than the collectors' peak

**Kind:** check sensitivity (benchmark process; the library did what it should). **Status:** confirmed (`tools/witnesses/F-029`,
intermittent), open: found by P4-S1 in the harness validation's `noise` check.

`tools/verify_run.py` holds the two readings of one quantity against each other: the peer's own series of resident memory (its
sampler, up to the end of the run) and the collectors' peak (`VmHWM` read from outside, the last time the collector looked). A run
fails when the series reads more than the peak by 2 % and a page. In two of four takes of `validate.py noise` (the library's one-way
1 KiB point, `--quick`, the observer of the validation reading `/proc` and the CPUs' frequency every 20 ms beside the collectors) one
of the three runs ended `failed`: *the run record cannot be built: the verdicts of the run disagree with the rules or the summaries:
req.verdicts.json: summary req.json: the series reads 17043456 bytes resident, the collectors' peak is 16662528* (2.3 %; the other
take: 16957440 against 16482304, 2.9 %). The same point without the observer ran 84 times in the first forms of the witness, and the 340 runs of the tables of P4-S1 (no
observer) had no such failure. The runner marks the run `failed` and takes it again when
invoked again, so a sweep loses no data, and the validation's `noise` check ends with a `TypeError` traceback (it reads
`bench` of every run folder, and a failed run has none) instead of saying that a run failed.

```
$ tools/witnesses/F-029/run.sh
a run failed with the series above the collectors' peak: yes
```
(the output is `no` on a take that does not show it: up to 8 takes of the check, about five minutes.)

**What is not known.** Which side is late. The peak is a high-water mark sampled by the collectors at their last look; a process
that is still growing after it (the sender's queue, 16 MiB resident) is read higher by a sampler that runs to the end. The bound
of 2 % and a page was chosen for processes of tens of megabytes at rest. Not changed here: the owner's choice of what the check
may assume about the collectors' last look (ledger).

**Seen again in P4-S3:** one repeat of the stage's sweeps (`msgsize_iops`, library, 256 B, repeat 5: the series reads 13295616 bytes resident, the collectors' peak is 13025280, 2.1 %) ended `failed` with the same message; the runner took it again when invoked again and the second take completed.

**Seen again in P4-S6:** `peers_iops`, the library, 64 senders (65 processes, each with its own series and collector): 5 of 5 repeats of the first take ended `failed` with this message (the series 2 to 22 % above the peak in one or two of the senders) and 2 of 5 of the retake; at 32 senders 1 of 5; none at 16 and below. The chance that one of the processes is read above its peak grows with their number. The point's median rests on the repeats that completed.
