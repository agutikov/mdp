# F-072 — A one-way 1 KiB run failed `bounded_memory` once: a late step of the receiver's resident size

**Kind:** flaky verdict; whether the library or the bound of the verdict is wrong is not established. **Status:** confirmed as
observed (`tools/witnesses/F-072`: the evidence of the run), found by P4a-S6, open: not triaged, not fixed.

**What happened.** In the neutrality takes of P4a (`msgsize_iops`, 1 KiB, variant `unoptimized`, default configuration; final
build `8f5e0745f9154e15814f23f6b54eb1ca8e83e628`; orientation only: profile `performance`, governor `powersave`) one run's
receiver ended with `unexplained memory grows 17.33 MiB over the last third`, limit 16.00 MiB. Its integrity, delivery and loss
verdicts passed. The runner's flag `verdict_failed` kept the run out of the medians; the take of the same point and repeat that
followed passed.

```
$ tools/witnesses/F-072/run.sh        # after ninja -C build
```

The output (`expected.txt`) is the same each time, because the evidence is banked: the resident size steps up by about 14 MiB
within the last third and is flat after it, while the confirmation entries stay below their earlier high-water mark and the
delivery queue is at its longest of those points. A step is not a growth that goes on with the messages.

**How often.** All one-way 1 KiB runs of both builds taken in the stage ([results/p4a/memory.md](../../../results/p4a/memory.md),
`python3 results/p4a/memory.py runs/p4a runs/p4a-mem runs/p4a-mem2 runs/p4a-mem3` over the stage's raw runs, which are not
committed): the final build failed 1 of 21, the reference (`5ad1091`) 0 of 20. These counts do not tell the two builds apart.
The largest growth of a reference run is 3.76 MiB; the final build has a few runs near 5.9 MiB and the one above the limit.

**Not established.** What the memory of the step is (the allocator's resident pages after the longer queue, or something of the
library); whether the reference can show the same step. Related: [F-021](F-021-oneway-flood-memory.md) (this verdict and what
the allocator keeps on a one-way flood).

**Effect.** A one-way 1 KiB run can be left out of a report's medians and has to be taken again; it claims no goodput.
