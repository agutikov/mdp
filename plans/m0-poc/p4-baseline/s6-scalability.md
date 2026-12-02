# P4-S6 — Scalability

**Goal.** Peers, topologies and cores.

## Work

1. Peers 1,2,4,8,16,32,64 × topologies 1:1, N:1, 1:N, N:N (several `mdp_peer` processes, pinned); cores 1,2,4,8,unrestricted for the instance's two threads and the app thread.
2. Per-peer fairness; peer-table growth, pending-confirmation state, eviction behaviour; CPU per message versus peers; where the two-thread model saturates (sender thread vs receiver thread utilization).
3. Compare with framed TCP using the same number of connections.
4. The primary workload ([Q-013](../../decisions/Q-013-primary-workload.md)): N:1 incast of 4 KiB request/response (N clients, one server; receiver socket drops, protocol-goals W-7); N `mdp_peer` pairs side by side, one context each, pinned to their own cores (lanes, W-11).
4. Results are committed as `results/` tables + a page `p4-baseline/<stage>.md` (analysis in words, numbers from the table), every row with build commit, sweep file, repeat count, spread, fingerprint and eligibility; ineligible runs listed.

## Files in scope

sweeps, `results/`.

## Exit criteria

- Scaling curves and the first saturated resource per configuration (evidence: per-thread CPU).

## Sweeps after the last edit

Sweeps re-run after the last edit.
