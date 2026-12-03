# F-022 — one point of an iops sweep does not reproduce within its stated spread

**Kind:** performance (measurement noise of the system under test on this host, not an error of the harness). **Status:**
confirmed (`tools/witnesses/F-022`), open: understood in part; found by P3-S6 (the reproducibility check).

The library's one-way 1 KiB point of `msgsize_iops` (`--quick`, 4 CPUs shared by both processes, this laptop on the `balanced`
profile, AC on, governor `powersave`) varies by 21 % (range / median) over nine repeats of three invocations, against the sweep's
10 %. In three takes of the reproducibility check the two invocations' medians differed by 1.8 % (one invocation's own repeats spread
15 %), by 16.9 % and by 3.0 %. The other points of the same sweep (the two baselines at 64 B and 1 KiB, the library at 64 B) agree between
two invocations within 2 % and have a spread of repeats of 0.4 % to 4.6 %.

```
$ tools/witnesses/F-022/run.sh
range / median over the 9 repeats: rate N %; rate per MHz N %
FAIL: the repeats of this point agree within the sweep's 10 % range / median (N %)
the frequency does not explain the spread of the rate (N % -> N % when divided by it)
```
What was found: the rate is not spread evenly but in two clusters, about 257 to 262 thousand and about 306 to 312 thousand messages per
second (in the last take, five repeats in the low and four in the high cluster; the first take, 250 to 307 thousand, was less clear); the mean frequency of the CPUs the threads ran on
(sysfs `scaling_cur_freq`, read every 20 ms) from 3163 to 3422 MHz, which explains about a third of the spread (the rate per MHz still
varies 14 %). The CPU time per message of the same repeats is steady (8463 to 8613 ns, 1.8 %): what varies is how much work gets done
in the 3 s, not what a message costs. The library runs five or six threads in each of two processes on four CPUs; how they were placed
on the four CPUs was not recorded and is the first thing to look at. Not understood further without the `performance` profile and
cores kept free of other work (O-091).

**Disposition.** Not a defect of the harness: it reproduces the noise it measures. For P4: the noise floor of this class of point is
not 10 %; P4-S1's measured floor replaces the sweep's limit (O-085) and should be taken per point from repeats of more than three and
from the CPU time per message where the rate is the noisy figure. The sweep limit of `msgsize_iops` (10 %) is not met at this point on
this host.

**P4-S1 (profile `performance`, governor `powersave`, EPP `performance`; orientation only, O-100).** Not reproduced: three takes of
`validate.py noise` (nine repeats each) gave a range / median of 5.7, 8.7 and 6.0 % (a fourth stopped at F-029) with the mean frequency
of the CPUs at 4.16 to 4.39 GHz, and the five repeats of the full `msgsize_iops` sweep 4.6 %. The point is listed in `results/noise.json`
with its own bound (9 %); the finding stays open, because one host state and three takes do not show that the cause is gone.
Commands and tables: [results/env.md](../../../results/env.md), section 7.
