# P2-S2 — Timing in the library, histograms

**Goal.** Per-message timestamps and tail-latency histograms with bounded memory and a measured, reported cost; zero cost when off.

## Work

1. Stamps: send call, first transmission, `received_by_peer` (named `delivered` once Q-014 is built; the second confirmation is not stamped, it is removed), receive-queue entry, `receive()` return; `steady_clock`, no allocation per message.
2. Latency histograms per peer and instance: fixed-memory log-linear (HdrHistogram-style; use the library chosen in P1a-A0's survey if adopted, else a small in-tree class) with p50/p95/p99/p99.9/max and a stated relative error bound.
3. Optional per-message record ring buffer (off by default, capacity configured, overwrites oldest, counts overwritten) for post-run analysis.
4. Open-loop correction in `mdp_peer`: latency measured from the intended send time (`start + n/rate`), reported next to uncorrected.
5. Config keys (`latency_histograms`, `message_trace_capacity`) with generated docs `--check`; stats schema version bump; peer summary fields added.
6. Overhead measurement: `perf stat` of a fixed scenario with histograms off/on/trace on; report numbers with their commands; nothing hidden.

**Catalogue.** Metrics of `docs/metrics/` that this stage exports (`delivery_confirmation_time`, `tail_library_latency`, `latency_from_intended_time`, the 95th percentile of the `tail_*` metrics) change their Status page by page and their predicate check in `tests/metrics/metric_checks.py` becomes a run check applied to the peer's summary; `tools/gen_metrics_index.py --check` fails on a page that names a field that does not exist.

## Files in scope

`include/mdp/stats.h`, `src/mdp/` (timing, histogram), `src/peer/`, `tests/`, docs and schemas.

## Exit criteria

- Histogram vs an exact sorted reference on random, bimodal and heavy-tailed data: error within the stated bound (unit test, seeded).
- Off-mode adds no allocation or branch beyond one predictable test (asserted by a counting-allocator test hook and reviewed in the diff).
- Overhead report committed; invariance harness and property tests unchanged and green.

## Sweeps after the last edit

Gate; heavy suite; TSan with two instances polling histograms under load.
