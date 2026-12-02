# P4-S1 — Environment characterization and noise floor

**Goal.** Know the machine and the ceiling before reading any MDP number.

## Work

1. Fingerprint: CPU/SMT/NUMA, governor (owner commands if not `performance`), turbo, NIC, MTU, kernel, loopback/veth qdisc state, `lo` netem absent (verify).
2. Ceilings with `iperf2` and `udp_mmsg`: loopback and veth pps and GB/s versus message size and core count (the numbers any MDP result is read against).
3. Noise floor: repeat one reference run ≥ N times on each configuration; record CV and the minimum detectable difference (used for "within noise").
4. Decide and record the benchmark build (`buildtype=release`, flags) and pinning scheme used by every later stage.

## Files in scope

sweeps, `results/env.md`.

## Exit criteria

- `results/env.md` with fingerprint, ceilings and noise bound; later stages cite it.
- Results are committed as `results/` tables + a page `p4-baseline/<stage>.md` (analysis in words, numbers from the table), every row with build commit, sweep file, repeat count, spread, fingerprint and eligibility; ineligible runs listed.

## Sweeps after the last edit

Sweep re-run once to confirm the noise bound.
