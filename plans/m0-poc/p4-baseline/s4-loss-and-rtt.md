# P4-S4 — Loss and RTT

**Goal.** Resilience curves under identical netem for MDP and TCP.

## Work

0. The primary workload first ([Q-013](../../decisions/Q-013-primary-workload.md)): 4 KiB request/response at loss 0.1, 1, 5 % and RTT native, 0.1, 1 ms: requests per second, round trip tail, stalls in the time series (protocol-goals W-1: new messages held at the `max_enqueued_packets` span), where the fixed timeout sets the tail (W-2); the same with a 64 / 256 MiB transfer on the pair (W-3).
1. Loss 0, 0.001, 0.01, 0.1, 0.5, 1, 5, 10, 25, 50, 75, 90 % (uniform; then burst/Gilbert at a few rates) × RTT native, 0.1, 0.5, 1, 5, 10, 50 ms — single-parameter sweeps first (R-3), a small 2-D grid only where an interaction shows.
2. Goodput, completion time, tail latency, retransmission/confirmation overhead; TCP framed under the same netem; MDP head-of-line behaviour (H4): small messages interleaved with large under loss (mixed-size scenario).
3. Retransmission-timeout settings recorded as pinned parameters; where MDP's fixed RTO dominates the result, say so (no adaptive RTO in M0).
4. Results are committed as `results/` tables + a page `p4-baseline/<stage>.md` (analysis in words, numbers from the table), every row with build commit, sweep file, repeat count, spread, fingerprint and eligibility; ineligible runs listed.

## Files in scope

sweeps, `results/`; netem set up by the owner (`env/`).

## Exit criteria

- Curves, the loss/RTT where MDP and TCP cross, and the H4 observation (supported / not / not tested).

## Sweeps after the last edit

Sweeps re-run after the last edit.
