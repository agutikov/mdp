# F-058 — a run whose load made no progress in the window is a damaged record to the report

**Kind:** bug (benchmark process: a measured zero taken for a broken record). **Status:** found in the owner's quick pass (`reqresp_outage/unoptimized.outage=2.0.r1.19e2e8873a`, see F-057), fixed, regression ([regressions.md](regressions.md)).

`aggregate.run_metrics` counts as load sources the peers of role `sender` or `both` whose `msgs_per_s` is above 0, and a record with none is `Damaged: no load source with a rate in the record`. A run in which the load made no
progress in the window (an outage longer than the window, a stall) is a whole, valid record whose rate is 0: that is what was measured. The report did not die (`report.py` writes every other file and the run is listed under `Damaged run records`),
but it exits 1, the suite's report phase lists `TABLES: tools/bench/report.py exit 1` among its problems, and the run is in no table.

```
$ tools/witnesses/F-058/run.sh
1 load source(s), rate 0: DAMAGED: no load source with a rate in the record
```

Fixed: a load source whose rate is 0 is a load source (the rate in the tables is 0); a record with no peer of role `sender` or `both` is still damaged. The report's behaviour on a damaged run (listed under `Damaged run records`, every other file written, exit 1; in the suite the report phase names it among its problems) was already held by `tests/bench/test_report.py` (`test_damage`).
