# P4-S5 — Latency–throughput curves

**Goal.** Load curves and saturation behaviour, open-loop.

## Work

0. The primary workload first ([Q-013](../../decisions/Q-013-primary-workload.md)): 4 KiB requests open-loop at the offered loads below, round trip percentiles.
1. Offered load 10, 25, 50, 75, 90, 100 % of the measured ceiling (S1/S3) and overload; open-loop with the corrected latency (P2-S2); p50…p99.9, max.
2. Overload behaviour: queue growth, `queue_full` rate, rx-queue-full drops, stalls, memory growth (bounded-memory verdict), recovery after overload ends.
3. Per-peer fairness with N senders (jain index from per-source counts).
4. Results are committed as `results/` tables + a page `p4-baseline/<stage>.md` (analysis in words, numbers from the table), every row with build commit, sweep file, repeat count, spread, fingerprint and eligibility; ineligible runs listed.

## Files in scope

sweeps, `results/`.

## Exit criteria

- Curves with the knee marked; overload verdicts (bounded, recovers) evidenced.

## Sweeps after the last edit

Sweeps re-run after the last edit.
