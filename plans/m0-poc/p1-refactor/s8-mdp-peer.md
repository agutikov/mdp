# P1-S8 — `mdp_peer`: configurable load, verify and report

**Goal.** One executable that can play every role the P3 matrix needs, driven
only by flags and a config string, using only the public API. The CLI is not an
interface (O-010): free to rewrite.

## Flags (groups)

| Group | Flags |
| --- | --- |
| Identity | `--listen addr:port`, `--config "k=v,…"` (library config string), `--sockbuf` |
| Destinations | `--dest addr:port` repeatable (1:N, N:N by several processes), per-destination weight |
| Load | `--size N\|a,b,c\|min-max\|a:w1,b:w2` (fixed, list, uniform range, weighted mix; suffixes `B/KiB/MiB`, any size up to `max_message_size`, so 64 B … 4 MiB and beyond), `--profile iops\|bulk` (presets, see below), `--rate Nmsg/s\|Nbps\|max\|N%` of a stated reference, `--duration`, `--warmup`, `--count`, `--outstanding N` (closed loop), open-loop deadline scheduler |
| Pattern | `--pattern uni\|bi\|reqresp` (responder echoes; request-response measures RTT) |
| Verify | `--verify` (default on): every payload carries `{magic, src, seq, send_ts_ns, crc}` + deterministic fill; receiver checks, counts mismatches, duplicates and missing sequence numbers per source |
| CPU | `--cpu-sender`, `--cpu-receiver`, `--cpu-app` (affinity; library takes thread-affinity config for its two threads) |
| Reporting | `--log-level`, `--stats-interval`, `--csv path`, `--json path`, `--quiet` |
| Faults | `--drop-rate`, `--dup-rate`, `--reorder-rate`, `--seed` (filter hook, O-002; `tc netem` is the real thing for P3) |
| Lifecycle | after the duration the generator stops, the peer **drains** until nothing is pending (or `--drain-timeout`), then prints a final summary |

Exit status: 0 only if verification found no mismatch/duplicate/loss for
messages whose outcome is known and the drain completed.

## Two benchmark classes: small-message IOPS and large-message bandwidth

The two stress different things, so they are separate run profiles with
different primary metrics and different defaults; the peer reports both sets of
numbers in every run but flags which one is primary.

| Profile | Messages | Primary metric | Also reported | Defaults |
| --- | --- | --- | --- | --- |
| `iops` | ≤ one packet (64 B … ~1 KiB) | messages/s (and packets/s) | CPU per message, latency p50…p99.9, confirmation overhead | large `--outstanding`, small `--stats-interval` granularity, no pacing unless `--rate` |
| `bulk` | 1 MiB and up (1, 4, 16, 64 MiB) | goodput GB/s (payload bytes of verified, delivered messages per second; also Gbit/s) | CPU per byte, per-message completion time, retransmitted bytes share, reassembly memory | small `--outstanding` (few messages in flight, bounded by `max_reassembly_bytes`), message completion time recorded instead of per-packet rates |

`--profile` only sets defaults; every flag can still be overridden. Bulk runs
need fragmentation (S7) and are skipped with a clear error before it exists.
Both profiles verify and drain exactly as other runs; goodput is quoted only
under Q-003. Mixed small+large traffic (`--size 64:90,1MiB:10`) is a third,
separate scenario for later head-of-line analysis, not a profile.

## Notes

- Open-loop pacing uses intended send times (deadline schedule), so a stall
  shows up as latency later (P2 defines the correction); no `sleep` per
  message.
- Payload layout is documented in `docs/` as the peer's *test payload*, not the
  protocol.
- The peer does no measurement beyond what P2 adds; here it only counts and
  verifies.

## Exit criteria

- Size coverage: one run each of `--profile iops` (64 B, 1 KiB) and `--profile bulk` (1 MiB, 4 MiB) on loopback, both verifying and draining; the summary names the primary metric and reports it in the right unit (msg/s vs GB/s) with the other class's numbers present too.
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
