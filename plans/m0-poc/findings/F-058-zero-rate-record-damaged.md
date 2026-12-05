# F-058 — a run whose load made no progress in the window is a damaged record to the report

**Kind:** bug (benchmark process: a measured zero taken for a broken record). **Status:** found in the owner's quick pass (`reqresp_outage/unoptimized.outage=2.0.r1.19e2e8873a`, see F-057), see [regressions.md](regressions.md) once fixed.

`aggregate.run_metrics` counts as load sources the peers of role `sender` or `both` whose `msgs_per_s` is above 0, and a record with none is `Damaged: no load source with a rate in the record`. A run in which the load made no
progress in the window (an outage longer than the window, a stall) is a whole, valid record whose rate is 0: that is what was measured. The report did not die (`report.py` writes every other file and the run is listed under `Damaged run records`),
but it exits 1, the suite's report phase lists `TABLES: tools/bench/report.py exit 1` among its problems, and the run is in no table.

```
$ tools/witnesses/F-058/run.sh
1 load source(s), rate 0: DAMAGED: no load source with a rate in the record
```
