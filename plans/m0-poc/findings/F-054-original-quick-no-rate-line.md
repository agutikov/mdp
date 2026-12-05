# F-054 — the original has no rate line to keep in a quick window: its item fails at the quick scale

**Kind:** bug (benchmark process: a quick window shorter than what a reader of the original's output needs). **Status:** found in the owner's quick pass (`runs/suite-unoptimized-d28cab4e9a9c-quick-par4-1`, item `cores_iops-original`), fixed, regression ([regressions.md](regressions.md)).

The original prints one `send: ... rcvd: ... data: ...` line per second and never stops by itself. The runner kills it `duration` seconds after the start and keeps the lines after the first `max(2, int(warm-up) + 1)`
(`runner.finish_original`: the zero line at the start, a partial interval, the warm-up). The quick window is 1 s with a 0.5 s warm-up: two lines are printed when the original is killed, two are dropped, none is kept, and the run
ends `FAILED: the original printed no rate line for sender_tx_pps after the first 2` (exit 1, twice; alone, so it is not an effect of the lanes).

```
$ tools/witnesses/F-054/run.sh
quick window 1s, warm-up 0.5s: the original is killed at 1 s, 2 lines printed: FAILED: the original printed no rate line for sender_tx_pps after the first 2
```

A wrong answer of the quick scale (R-33: all items can run), not a legitimate outcome: the original has nothing but those lines, so the quick run of it has to last for the lines it keeps.

Fixed: the original is killed at `runner.original_kill_at`, the duration and no earlier than the lines it keeps need (the dropped ones plus a second: 3 s at the quick window; the full scale is unchanged, its duration is longer); the witness's expected output records the fixed behaviour.
