# F-060 — the quick pass takes every profile job, where the plan names eight

**Kind:** bug (benchmark process: `run` and `plan` decided an item by different rules). **Status:** found in the owner's quick pass (`runs/suite-unoptimized-d28cab4e9a9c-quick-par4-1`: 31 of the 32 profile jobs ran, among them the heavy ones the quick selection leaves out), fixed, regression ([regressions.md](regressions.md)).

`plan --scale quick` calls `item_status(..., scale)` and says `not selected (quick)` for the 24 profile jobs outside the named subset. The commands that run (`run`, `all`: `Suite.decide`) and the schedule they build (`schedule_for`) called it without the scale, so the item
was decided as at the full scale and every job was taken, with the short windows. The quick pass of the owner took 31 profile jobs in lanes (and most of the failures of that pass were among the heavy ones: `oneway_senders16`, `reassembly_bound_1mib`), the bound printed by `plan` counted eight.
`test_quick_budget` held the plan's numbers, not what `run` took.

```
$ tools/witnesses/F-060/run.sh
profile jobs the quick plan selects: 8; profile jobs the quick run took: 32
```

Fixed: `Suite.decide` and `schedule_for` pass the scale to `item_status`; a test runs the quick scale on the fixtures and holds that what is taken is what `plan` selects. The 20 minutes of that pass were the 31 jobs and the failures of items retried and retaken (the bound of the plan, 14.1 min sequential, counted eight jobs).
