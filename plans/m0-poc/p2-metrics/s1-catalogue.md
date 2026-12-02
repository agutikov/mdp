# P2-S1 — Metrics catalogue

**Goal.** Every metric of the ideas' table is defined once: formula, unit, where it is measured, cost, and the invariant that must hold. Nothing is measured before it is defined.

## Work

1. One page per category in `docs/metrics/` (throughput, goodput, latency, tail latency, reliability, recovery, protocol overhead, resources, CPU efficiency, kernel, stability, internal state), numbered `NN-name`, product voice (current state only; no plan ids).
2. Definitions pinned to existing names: library counters in `docs/statistics.md`, peer fields in `docs/peer-summary.md`; where a metric needs something not yet exported, the page says "not available" and P2-S2…S4 add it.
3. Latency kinds: one-way (same host only, O-006), confirmation time (send call → `received_by_peer` event), delivery-confirmation time, RTT (request-response). State the clock (`steady_clock`) and what a stall does to each (coordinated omission: latency counted from the intended send time for open-loop runs).
4. Goodput exactly as Q-003: verified, delivered, drained; otherwise "wire rate". Overhead = header + confirmation + heartbeat + retransmitted bytes ÷ total bytes, with the packet classes the library already counts.
5. Per metric an **invariant check** (a test or a named runtime check): e.g. goodput ≤ payload bytes sent; Σ packet classes = total; delivered ≤ sent; percentile monotone; retransmitted share ≥ 0 and consistent with F-014's witness.
6. Settle F-014 (`retransmitted_bytes_share` wrong under the peer's own drop filter) here as a wrong answer: witness exists; fix lands in P2-S3 with the corrected definition.

## Files in scope

`docs/metrics/`, `tests/metrics/` (invariant checks), `tools/gen_metrics_index.py` (+ `--check`), plans notes only for questions.

## Exit criteria

- Each metric has a definition and an invariant check that fails when the definition is violated (shown once by breaking a counter in a scratch build).
- Index generated and `--check`ed; release-voice and link checks pass.

## Sweeps after the last edit

Gate; generator `--check`; link check over `docs/`.
