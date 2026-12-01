# P1-S8 — `mdp_peer`: configurable load, verify and report

**Goal.** One executable that can play every role the P3 matrix needs, driven
only by flags and a config string, using only the public API. The CLI is not an
interface (O-010): free to rewrite.

## Flags (groups)

| Group | Flags |
| --- | --- |
| Identity | `--listen addr:port`, `--config "k=v,…"` (library config string), `--sockbuf` |
| Destinations | `--dest addr:port` repeatable (1:N, N:N by several processes), per-destination weight |
| Load | `--size N\|a,b,c\|min-max` (fixed, mix, uniform), `--rate Nmsg/s\|Nbps\|max\|N%` of a stated reference, `--duration`, `--warmup`, `--count`, `--outstanding N` (closed loop), open-loop deadline scheduler |
| Pattern | `--pattern uni\|bi\|reqresp` (responder echoes; request-response measures RTT) |
| Verify | `--verify` (default on): every payload carries `{magic, src, seq, send_ts_ns, crc}` + deterministic fill; receiver checks, counts mismatches, duplicates and missing sequence numbers per source |
| CPU | `--cpu-sender`, `--cpu-receiver`, `--cpu-app` (affinity; library takes thread-affinity config for its two threads) |
| Reporting | `--log-level`, `--stats-interval`, `--csv path`, `--json path`, `--quiet` |
| Faults | `--drop-rate`, `--dup-rate`, `--reorder-rate`, `--seed` (filter hook, O-002; `tc netem` is the real thing for P3) |
| Lifecycle | after the duration the generator stops, the peer **drains** until nothing is pending (or `--drain-timeout`), then prints a final summary |

Exit status: 0 only if verification found no mismatch/duplicate/loss for
messages whose outcome is known and the drain completed.

## Notes

- Open-loop pacing uses intended send times (deadline schedule), so a stall
  shows up as latency later (P2 defines the correction); no `sleep` per
  message.
- Payload layout is documented in `docs/` as the peer's *test payload*, not the
  protocol.
- The peer does no measurement beyond what P2 adds; here it only counts and
  verifies.

## Exit criteria

- Scenario table in the stage file's test (`tests/peer/`): 1:1 uni, 1:1 bi,
  1:1 reqresp, 4:1, 1:4, 2:2 on loopback with small counts, all verifying and
  draining, and reporting CSV/JSON that parse and satisfy the S4 conservation
  checks; `--count` runs reproduce the same delivered set for equal `--seed`.
- Failure demonstrations: a payload corrupted by the filter hook with
  `checksum=off` is *detected by verification*; with `crc32` it is
  *dropped and retransmitted* (two behaviours, both shown).
- Affinity flags verified through `/proc/<pid>/task/*/stat` in a test.

## Sweeps after the last edit

Scenario table; sanitizers; gate.
