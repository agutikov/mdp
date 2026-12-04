# P5-S12 — Assemble the optimized variant, headroom, report

**Goal.** The `optimized` variant is the sum of the kept deltas, reproducible by one commit, with its effect shown
alone and cumulative, and what is left written from the profiles.

## Work

1. Cumulative build: apply the kept deltas in order, on `devel` (they already are); the commit is the `optimized`
   build id; the tag `mdp-optimized` is the owner's (O-071), the command is printed; sweep files may then list
   `optimized`.
2. **Per-delta table**: each delta alone (against `unoptimized-peer`) and cumulative, per target metric and per
   must-not-move row, with spread, so interactions are visible; rejected candidates listed with their
   `evaluation/` files.
3. **Full re-take**: every P4 sweep that is marked ready, for `unoptimized-peer` and `optimized`, interleaved,
   on one fingerprint (the suite: `./run_benchmarks.sh run --label optimized --peer <path>` and `compare` with the `unoptimized-peer` directory, as in S1); an ineligible run is listed, not dropped. The environment state is recorded; if it is
   still not the confirmed one (O-060, O-067, O-091), the table says "orientation only" and P6-S1 re-takes.
4. **Headroom**: re-profile the optimized build with the P4-S8 commands; per remaining bottleneck the share still
   recoverable with the evidence and the class (implementation / protocol-inherent / configuration / out of scope
   by R-7). An estimate carries its profile; it is not a promise.
5. Invariance of the cumulative build against the unoptimized build on every scenario; the delivered set and bytes equal.
6. Page `p5-optimizations/report.md`; STATUS; ledger; open items up to the milestone; `findings/` register has
   no open wrong-answer row without a witness and an owner-visible disposition.

## Files in scope

`plans/`, `results/p5/`, `tools/bench/` (comparison), nothing in the library.

## Exit criteria

- One command re-takes the per-delta and the cumulative table; the cumulative invariance passes; the headroom
  list cites profiles; all of S1-S11 closed or dropped with a note.

## Sweeps after the last edit

Full gate and the heavy suite on the last commit; the full re-take above.
