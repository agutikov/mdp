# P2-S3 — Recovery and reliability metrics

**Goal.** Retransmission latency, retry-count distribution, recovery time after a loss burst or outage, duplicates and reorder distance — each producing known values from scripted fault patterns.

## Work

1. Library counters/histograms: retries per message (distribution), time from first loss to message completion, per-block retries for large messages, duplicates received, reorder distance (id gap at arrival), stale drops, spurious retransmits (retransmitted although the original later proved delivered).
2. Fix F-014 per the P2-S1 definition (retransmitted bytes counted from the library's own counters, independent of the peer's fault filter); witness moves to regressions with the fixing commit. The check `retransmitted_share_peer_field` in `tests/metrics/metric_checks.py` skips runs with the peer's fault flags (the field is wrong there); the fix removes that skip, so the drop run of `tests/metrics/run_metrics.py` exercises it, and tightens `predicate_retransmitted_share` to the exact share. Filter duplicates are not retransmissions (O-039).
3. Scripted fault patterns through `loss_filter`: single drop, burst of k, periodic drop, outage of T ms, duplicate every n, reorder window w; each with an analytically known expected value (e.g. outage T with RTO r and back-off b ⇒ recovery time bounds).
4. Recovery-time metric definition for outages: first lost datagram → last gap closed, measured at the sender from events.
5. Extend peer summary and stats schema; docs generated `--check`.

**Catalogue.** The recovery metrics of `docs/metrics/06-recovery.md` (all `not available` or `partly`) are exported here: each predicate check becomes a run check on the scripted patterns, and the page's Status changes with it.

## Files in scope

`src/mdp/` (counters, histograms), `src/peer/`, `tests/metrics/`, `tools/witnesses/F-014`, docs.

## Exit criteria

- Each scripted pattern asserts the expected value or bound; conservation invariants hold (sent = delivered + timed-out + outstanding).
- F-014 witness green; row moved to regressions.

## Sweeps after the last edit

Gate; property tests with fresh seeds; heavy suite once.
