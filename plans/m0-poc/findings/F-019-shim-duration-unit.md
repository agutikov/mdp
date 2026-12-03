# F-019 — the runner starts the loss shim with a duration it cannot read

**Kind:** bug (the benchmark process, not the library; loud, no wrong number). **Status:** found by P3-S6 (the harness
validation), fixed in P3-S6, regression ([regressions.md](regressions.md)).

`tools/bench/plan.py` writes every time of a command line with a unit (`fmt_s`: `4s`), the shim included:
`tools/udp_shim.py --listen ... --target ... --drop-fwd 0.05 --drop-rev 0.05 --seed 1 --duration 34s`. The shim's
`--duration` is a float in plain seconds, so argparse refuses it (`invalid float value: '34s'`, exit 2) and the runner ends
the run with `shim exited with status 2 before it opened its port`. Every sweep with `loss_via = "shim"`
(`loss_wide_shim` and its likes) failed at the start of every run since the runner exists; the plans were checked against the
flags of the built programs (`tests/bench/test_sweep.py`) and against `tools/env`, not against the shim's own parser.

**Witness.** `tools/witnesses/F-019/run.sh` prints the duration the plan passes and whether the shim accepts it:

```
the plan passes the shim --duration 40s
the shim accepts it: no
```

**Fix** (`tools/bench/plan.py`, `tools/udp_shim.py` `parser()`, test in `tests/bench/test_sweep.py`; the witness's
`expected.txt` records the fixed behaviour). The plan passes seconds as a plain number (what the shim reads); the plan test parses the shim's arguments with the
shim's own parser, so that a flag the shim cannot read fails the gate.
