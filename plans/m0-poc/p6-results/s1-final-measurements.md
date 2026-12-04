# P6-S1 — Final measurement pass

**Goal.** The numbers of the report come from one pass on one stated environment, not from whichever stage
happened to take them.

## Work

1. **State check first** (read, never change): AC, platform profile, governor, turbo, the owner-run cycle of
   `tools/env/README.md` (O-067) and the validations of O-089/O-091 done or not. The state is written into
   `results/env.md`'s successor section with the fingerprint; if it is not the confirmed one, every table
   carries "orientation only, <state>" and the report's first page says so. The owner's commands that would
   confirm it are listed (CLAUDE.md: given, never run).
2. **Pass** (this stage is the suite run on the final builds, guide [tools/bench/README.md](../../../tools/bench/README.md), "The benchmark suite": `./run_benchmarks.sh all --label <build>` for each final build, one data directory each, kept in `results/suite/<directory>/`; then `./run_benchmarks.sh compare <final> <P4 directory>` against the owner's full run of the P4 build (O-120) and the P5 report's directories; the list below is what it covers): every sweep marked ready in the coverage table, for the variants `unoptimized-peer`, `optimized`,
   `tcp_framed`, `udp_mmsg`, iperf2 and, where its peer allows (`cores`, 1 KiB, one-way, packets per second,
   labelled unreliable, Q-003), `original`; with the sweeps' own repeats, warm-up and duration, no `--quick`,
   A/B interleaved between the two MDP variants. Rows that need the owner's hardware or the netns/netem cycle
   and were not run stay "not run (environment not confirmed)" with their command.
3. The noise bound is re-derived on this state (`tools/bench/noise.py`) and the "within noise" statements of
   the report use it.
4. Ineligible runs are listed with their verdict, never dropped; a flaky point (F-022) is reported with its
   spread.
5. `tools/bench/report.py runs --out results`: the committed tables and plots are regenerated; `--check` passes.

## Files in scope

`results/`, `tools/bench/` (only defects found, as findings first), `plans/`.

## Exit criteria

- One command (listed in the page) regenerates every table of the report from the committed run summaries; the
  fingerprint and state are on every table; the list of not-run rows with commands is complete (it is the suite's `check` table and its report's not-run section); the suite directories of the final builds are kept in `results/suite/` and `report --check` accepts each.

## Sweeps after the last edit

This stage is the sweeps. The gate if tooling changed.
