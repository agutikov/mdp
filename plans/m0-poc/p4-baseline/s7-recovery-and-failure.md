# P4-S7 — Recovery and failure

**Goal.** Burst loss, outage, peer kill/restart, duplication, reordering.

## Work

1. Burst loss of k packets, outage of T (netem 100 % loss for T), duplication 1–10 %, reordering windows; recovery time distribution and goodput dip.
2. Peer kill and restart (F-012 behaviour at its P1a disposition): time to resume, messages with unknown outcome, state released (eviction).
3. One message held back (the packet filter drops every transmission of one chosen message for a time T; `mdp_peer` option added in P3-S3) while 4 KiB request/response runs: does the rest keep flowing (protocol-goals W-1)? Recovery time of a request after a burst ([Q-013](../../decisions/Q-013-primary-workload.md)).
4. Heterogeneous conditions: peers behind different netem profiles in one run.
5. Results are committed as `results/` tables + a page `p4-baseline/<stage>.md` (analysis in words, numbers from the table), every row with build commit, sweep file, repeat count, spread, fingerprint and eligibility; ineligible runs listed.

## Files in scope

sweeps, `results/`, driver for outage/kill.

## Exit criteria

- Recovery table with expected-vs-observed; limitation list as findings with witnesses.

## Sweeps after the last edit

Sweeps re-run after the last edit.
