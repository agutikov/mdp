# F-021 — the receiver of a one-way flood fails `bounded_memory` after a few seconds

**Kind:** check sensitivity (the bound of the verdict), not a library or a peer memory leak. **Status:** found by P3-S6 (the reproducibility
check of an iops sweep), fixed, regression ([regressions.md](regressions.md)).

Two `mdp_peer` processes on the loopback, one-way, 64 B messages, the sender unpaced, default configuration (also with
`--block-size 1KiB`, and with the histograms of the benchmark runner on or off). For 1 s the receiver's verdict `bounded_memory`
passes; for 4 s (about 1.1 million messages) it fails:

```
$ tools/witnesses/F-021/run.sh
1s: bounded_memory pass
4s: bounded_memory fail
```
(`resident memory 148.62 MiB above the bound 114.91 MiB`; the 1 s run reports `unexplained memory grows 12.53 MiB over the last
third`: the memory grows with the number of messages. The sender passes.) 
**Cause** (triaged; commands in the fixing commit). Not the peer's verifier: the receiver fails the same with `--no-verify`. Not an
unbounded library structure: the resident memory rises linearly with the messages (about 130 bytes each) up to a plateau (200 MiB at
about 1.6 million messages, then flat to 3 million and beyond), while the delivery queue, reassembly and pending-transmission gauges
stay near zero. What fills it is the gauge `pending_confirmations`: the receiver window keeps an entry per received message until the
sender's watermark passes it and, per message the application took, a delivered entry that is repeated `delivered_repeats` times with
a back-off (100 ms x (2 + 4 + 8 + 16 + 32), `src/mdp/receiver_window.cc` `poll()`), whatever the watermark does. At the rate of an
unpaced 64 B sender (about 270 thousand messages a second) that is about 1.7 million entries, two 64-byte allocator chunks each:
the 200 MiB. The count is bounded by the rate and the retention, not by a configured limit (`max_pending_confirmations` bounds only the
not-yet-passed entries). The verdict knew neither the entries nor that the allocator keeps what the library freed: its hard bound came
from the configured limits only, and its growth fit subtracted the present value of the gauges, so a queue or an entry set that
drains read as growth (1 KiB messages: 56 MiB over the last third with the queue between 0 and its limit).


**What it does to the benchmark.** The runner's `unoptimized` rows of the one-way sweeps (`msgsize_iops` and the other `iops`
sweeps whose duration is more than a second or two) end with a failed verdict: the run is complete, flagged `verdict_failed` and, by
the report's rule, left out of every median and listed with its reason. The harness behaves as designed; the numbers P4 wants of
the library at these rows do not exist until this is decided (a bound that follows the messages, a fix, or `--rss-slack` in the
plan for these rows).

**Fix** (`src/peer/verdicts.cc`, `src/peer/series.cc`, `src/peer/verdicts.h`, `docs/metrics/13-verdicts.md`; the witness's
`expected.txt` records the fixed behaviour). The series of the verdict evidence carries the gauge `pending_confirmations`; the
memory of the entries (`confirmation_entry_bytes`, 128, held to the structure of the window by `tests/test_confirmation_cost.cc`) is
added to the hard bound by its high-water mark, and the growth fit subtracts the high-water mark of what the gauges explain. Tests:
`tests/peer/test_verdicts.cc` (`memory_series`: the entries explain the memory, a drained queue does not read as growth, a leak on top
of either is still found, an explicit `--rss-limit` still limits the memory itself), the mutation `leak_buffer` is still caught
(`tests/mutation`, `verdict_fixtures`), and the heavy scenario `oneway_flood_memory` of `tests/peer/run_peer_tests.py` (3 million
messages). The library is unchanged; the retention of the entries is a protocol parameter (O-095).

**After the fix** (orientation only: profile `balanced`, governor `powersave`; a clean tree at the fixing commit; 3 repeats, 10 s):

```
$ tools/bench/run.py msgsize_iops --only variant=unoptimized,tcp_framed --only value=64,1024 --only repeat=1,2,3 --runs-dir RUNS    # 12 complete, none with verdict_failed
$ tools/bench/report.py RUNS --out OUT --orientation
msgsize_iops   class iops   4 points; runs: 12 used, 0 excluded, 0 not run, 0 damaged; ORIENTATION ONLY
| 64B  | unoptimized | orientation only | 3 / 3 | 322709 | 322083 .. 322917 | 0.3% |
| 1KiB | unoptimized | orientation only | 3 / 3 | 259622 | 244411 .. 261492 | 6.6% |
| 64B  | tcp_framed  | orientation only | 3 / 3 | 437827 | 435189 ..  440303 | 1.2% |
| 1KiB | tcp_framed  | orientation only | 3 / 3 | 334200 | 333919 ..  335700 | 0.5% |
```

(median msg/s, smallest .. largest, spread.) Before the fix the same command left the library's runs out of the medians (the 1 KiB
rows failed the growth fit too: the delivery queue, drained, read as growth).

