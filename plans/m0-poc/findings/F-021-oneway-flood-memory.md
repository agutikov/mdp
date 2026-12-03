# F-021 — the receiver of a one-way flood fails `bounded_memory` after a few seconds

**Kind:** bug or check sensitivity, not triaged (the library and the peer are untouched by P3). **Status:** confirmed
(`tools/witnesses/F-021`), open: parked for the owner; found by P3-S6 (the reproducibility check of an iops sweep).

Two `mdp_peer` processes on the loopback, one-way, 64 B messages, the sender unpaced, default configuration (also with
`--block-size 1KiB`, and with the histograms of the benchmark runner on or off). For 1 s the receiver's verdict `bounded_memory`
passes; for 4 s (about 1.1 million messages) it fails:

```
$ tools/witnesses/F-021/run.sh
1s: bounded_memory pass
4s: bounded_memory fail
```
(`resident memory 148.62 MiB above the bound 114.91 MiB`; the 1 s run reports `unexplained memory grows 12.53 MiB over the last
third`: the memory grows with the number of messages. The sender passes.) Whether the growth is the library's receive state or the
peer's verifier (the sequence bookkeeping of `src/peer/verifier.*`) was not looked at: the cause is the owner's to assign.

**What it does to the benchmark.** The runner's `unoptimized` rows of the one-way sweeps (`msgsize_iops` and the other `iops`
sweeps whose duration is more than a second or two) end with a failed verdict: the run is complete, flagged `verdict_failed` and, by
the report's rule, left out of every median and listed with its reason. The harness behaves as designed; the numbers P4 wants of
the library at these rows do not exist until this is decided (a bound that follows the messages, a fix, or `--rss-slack` in the
plan for these rows).
