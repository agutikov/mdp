# P2 — Metrics and correctness

**Goal.** Every metric of the ideas' table is defined, collected at a known
cost, and checked for self-consistency; payload integrity, exactly-once delivery,
bounded memory and eventual completion are verified automatically on every run.

Inputs: P1 library statistics (S4), `mdp_peer` verification (S8). Output: a
metrics catalogue and collectors that P3's runner calls.

Headline metrics follow the primary workload, 4 KiB request/response
([Q-013](../../decisions/Q-013-primary-workload.md)): completed requests per second, round trip p50 / p99 / p99.9, CPU
per request at both ends, retransmitted share, receiver socket drops; S1
defines them first, S3 adds the recovery time of a request after a loss burst.

## Stages

| Stage | Brief | Exit |
| --- | --- | --- |
| [S1 Catalogue](s1-catalogue.md) | One page per category (throughput, goodput, latency, tail, reliability, recovery, overhead, resources, CPU efficiency, kernel, stability, internal state): definition with formula, unit, where measured (library / peer / external tool), cost, and the invariant it must satisfy. Goodput = Q-003. Latency types: one-way (same-host only, O-006), confirmation time (send → received-confirmation event), delivery-confirmation time, RTT (request-response). | Each metric has a test or a named check that fails when its definition is violated (e.g. `bytes_goodput ≤ bytes_payload_tx`). |
| [S2 Library timing](s2-library-timing.md) | Timestamps at send call, first TX, confirmation event, delivery event; per-message record optional (ring buffer) and **off by default**; log-linear histogram (fixed memory, p50/p95/p99/p99.9/max) per peer and overall; coordinated-omission correction for open-loop pacing (latency measured from intended send time). | Histogram unit tests against an exact sorted reference on random data; error bound stated and tested; overhead of enabling measured once with `perf stat` (reported, not hidden). |
| [S3 Recovery metrics](s3-recovery-metrics.md) | Retransmission latency, retry count distribution, recovery time after a loss burst / outage (time from first loss to last gap closed), duplicates and reorder distance. | Scripted loss patterns through the filter hook produce known values; conservation invariants hold. |
| [S4 Process and kernel collectors](s4-collectors.md) | Per-thread CPU (from `/proc/<pid>/task/*/stat`), RSS, context switches, socket drops (`/proc/net/udp` drops, `nstat` counters `UdpRcvbufErrors`/`UdpSndbufErrors`, `UdpInErrors`), syscall batch fill from library gauges, allocations (`mallinfo2` or a counting allocator hook in test builds), queue sizes. cycles/instructions via `perf stat` wrapper, skipped with a loud notice when not permitted. | Collector self-tests on synthetic load (a busy thread pinned to a core reads ~100 % of that core); missing sources are reported as "unavailable", never as zero. |
| [S5 Correctness verification](s5-correctness-verification.md) | Run-level verdicts: payload integrity (CRC + pattern), unique delivery (per-source sequence bitmap), loss accounting (sent − delivered − timed-out = outstanding), bounded memory (RSS and gauges bounded by limits + slack, asserted from the time series), eventual completion (drain reaches zero gauges). A verdict is a JSON object; any `fail` makes the run's numbers ineligible for goodput claims. | Seeded fault-injection runs give the expected verdicts, including a deliberately broken receiver build (mutation: skip dedup, corrupt a byte, leak a buffer) that each check must catch. |
| [S5b MTU guard](s5b-mtu-guard.md) | A datagram larger than the MTU is an error, never fragmented (R-23, O-037): don't-fragment socket, MTU checked per peer before data, `EMSGSIZE` a per-peer error instead of failing the instance. | Error path tested without root; owner-run namespace script at MTU 1500; gate green. |
| [S5c Stop sequence](s5c-stop-sequence.md) | `stop(timeout)` loses nothing that was confirmed (Q-014): refuse new peers and ids, finish what was seen, close the socket, let the application drain, drop and count the rest at the timeout (owner's idea; O-038 ruled). | Confirmed set at the sender = set the receiving application got, under filter faults; gate green. |
| [S6 Output schema](s6-output-schema.md) | Versioned schema for run summary and time series (extends S4 of P1), validated in the gate; units and the meaning of every column in generated docs (`--check`). | Schema validation of real runs; docs generated, not hand-written. |
| [S7 Close](s7-close.md) | Report with a worked example per category from a real run; known blind spots listed. | Owner-readable report; gate green. |

## Rules

- Zero cost when off: no instrumentation affects the answer; enabled modes are
  measured and the overhead reported (configuration changes speed, never the
  answer).
- Where a metric cannot be sure (a clock step, a wrapped counter, a missing
  collector), detect, warn loudly, claim nothing.
- Measure only after checking governor and core placement (collectors print them
  in every summary).

## Exit criteria

Catalogue complete; each verification mutation caught; a P1 scenario run
produces a summary where every metric of the ideas' table is present or
explicitly "unavailable (reason)".
