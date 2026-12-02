# P1-S4 — Statistics model, logging levels, machine-readable output

**Goal.** Everything later stages and P2 need to observe is countable and
dumpable. No new metrics beyond counters/gauges here; histograms and CPU/kernel
collection are P2.

## Work

1. **Counters and gauges** (per instance and per peer, `stats_snapshot()` returns
   a copy; counters are relaxed atomics, gauges are read under existing locks):
   - packets/bytes TX and RX, split data / confirmation / heartbeat;
   - messages sent, received (packet-level), delivered to application, confirmed
     received, confirmed delivered, timed out;
   - retransmissions (data, confirmation), duplicates dropped, reordered seen;
   - malformed datagrams dropped (reasons enumerated);
   - gauges: pending transmissions, pending confirmations, incomplete
     (reassembling) messages, delivery queue length, `ccmid`, `pccmid`, peer
     count, `sendmmsg`/`recvmmsg` batch fill (sum and calls).
   Counters that need S6/S7 exist and read 0 until then.
2. **Logging**: levels `off|error|warn|info|debug|trace`, per-instance sink
   (stderr default, file or callback), format `ts level instance component msg`;
   `trace` compiled in only with `-Dmdp_trace=true` so release hot paths carry
   no branch (a documented build option; speed is not tuned, Q-002).
   Replaces every `printf` of the library.
3. **Output**: `stats_to_json()`, and a CSV time-series writer
   (one row per interval, stable column order, header line, `schema` version
   field); schema file `docs/stats-schema.json` plus generator
   `tools/gen_stats_schema.py --check` registered in the gate
   (generated file never hand-edited).
4. O-007 defaults (CSV + JSON) apply.

## Exit criteria

- Unit test: each counter increments exactly once per event in a scripted
  in-process sequence (sent/received/duplicated/malformed).
- Conservation invariants asserted in tests: bytes TX of A (data+control) =
  bytes RX of B + dropped, on loopback with the filter hook disabled and
  the receive buffer large; `packets_rx = sum over classes`.
- CSV and JSON parse with stock tools (`python -m json.tool`, `csv` module);
  schema `--check` passes.
- `mdp_peer` (old form) prints from the snapshot, not from internals.

## Sweeps after the last edit

Schema `--check`, gate, TSan run of two instances polling snapshots while
under traffic.

> Superseded in part: item 2 (logging) is replaced by spdlog in [S5b](s5b-spdlog.md) (Q-005); the stage is kept as the record of what S4 built.
