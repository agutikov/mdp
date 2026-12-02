# P2-S5 — Run-level correctness verdicts

**Goal.** Every benchmark run ends with a machine-readable verdict set; a failed verdict makes its numbers ineligible for goodput claims.

## Work

1. Verdicts (JSON object per run): `integrity` (payload crc + pattern), `unique_delivery` (per-source sequence bitmap: no duplicate, no gap), `loss_accounting` (sent − delivered − timed-out = outstanding at stop; outstanding = 0 after drain), `bounded_memory` (RSS and queue gauges within configured limits + stated slack over the whole time series), `eventual_completion` (drain reaches zero gauges), `no_library_failure`, `clock_sane` (no step/backward).
2. Implemented in `mdp_peer` + a post-run checker `tools/verify_run.py` reading CSV/JSON; the exit-status logic of the peer is derived from the same verdicts.
3. Mutation tests: deliberately broken builds (flag-gated test builds only: skip dedup, corrupt a byte after the crc, leak a buffer per message, stall the drain) — each verdict must catch its mutation; a run with a caught mutation is rendered ineligible.
4. Bounded-memory check from the time series: no unbounded growth fit over the last third of a long run (slope ≈ 0 within noise) plus hard limits.
5. Document the verdict set in `docs/metrics/` (generated field list `--check`).

## Files in scope

`src/peer/`, `tools/verify_run.py`, `tests/mutation/`, docs.

## Exit criteria

- Each mutation is caught by the intended verdict and only by plausible others; unmutated runs pass in the scenario table and the loss matrix.
- Verdict schema versioned and validated in the gate.

## Sweeps after the last edit

Gate; mutation suite; heavy suite.
