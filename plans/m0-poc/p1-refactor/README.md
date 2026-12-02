# P1 — Minimal refactoring, missing functionality, instrumentation

**Goal.** Turn the prototype into an instance-based library with an honest
reliable-delivery path and a configurable `mdp_peer`, without optimizing
([Q-002](../../decisions/Q-002-no-optimization-in-p1.md)) and without changing
the protocol concept, threading model or backend
([Q-001](../../decisions/Q-001-preserve-design.md)).

**Why first.** The original does not retransmit data or deliver to the
application ([F-002](../findings/F-002-no-data-retransmit.md),
[F-003](../findings/F-003-no-delivery-queue.md)); until it does, no throughput
is goodput ([Q-003](../../decisions/Q-003-goodput-needs-verified-delivery.md)).

## Stages (in order; each is one branch, merged back)

| Stage | Brief | Result |
| --- | --- | --- |
| [S0](s0-gate-and-baseline.md) | Gate, tag, original build, release-voice check, sanitizers | `./run_tests.sh` exists; `mdp-original` buildable |
| [S1](s1-audit.md) | Turn findings into witnesses; absorb `TODO.md` | register rows confirmed/refuted |
| [S2](s2-split.md) | Split `mdp.cc` into components, behaviour unchanged | same answers as original |
| [S3](s3-instance.md) | Encapsulate global state in an instance | two instances in one process |
| [S4](s4-stats-and-logging.md) | Statistics model, log levels, CSV/JSON | machine-readable stats |
| [S5](s5-api.md) | Library API; traffic generation moves to `mdp_peer` | API in `include/mdp/` |
| [S5b](s5b-spdlog.md) | Replace the hand-made logger by spdlog ([Q-005](../../decisions/Q-005-spdlog-for-logging.md)) | no custom logger code |
| [S6](s6-reliability.md) | Data retransmission, duplicate detection, delivery queue, watermark | verified reliable delivery |
| [S6b](s6b-buffers.md) | Raw data in `mdp::buffer` / `std::span`, no byte vectors ([Q-006](../../decisions/Q-006-raw-bytes-are-buffers-not-vectors.md)) | no `vector<byte>` in the code |
| [S7](s7-fragmentation.md) | Messages larger than one packet | up to configured max message size |
| [S8](s8-mdp-peer.md) | `mdp_peer` CLI: size, rate, destinations, duration, affinity | scriptable load/verify peer |
| [S9](s9-close.md) | Phase report, re-aim references, open items up | P1 closed |

S4 comes before S5–S7 so that every later stage is observable. S1 may run
alongside S2 only if no shared tree is used; default is sequential.

## Scope (all stages)

In: `src/`, `include/`, `tests/`, `tools/`, `meson.build`, `run_tests.sh`,
`README.md` (current state only), `CLAUDE.md` locations.

Out: anything on the R-7 list; any change whose purpose is speed; session ids
(O-004); congestion/flow control beyond configured queue limits.

## Wire changes allowed in P1 (Q-001)

Only: data retransmission needs none; fragmentation uses the existing
`MULTIPART` flag and `multipart_msg_block_seq_num`; block-bitmap confirmations
(S7) and the *delivered* confirmation entry (O-003) are new confirmation
payload content; header byte order becomes network order and `crc32` becomes a
real check (needed by the integrity verification of P2). Each is listed in the
S9 report. Nothing else.

## Exit criteria

1. `./run_tests.sh` passes: unit tests of wire/ack/dedup/retransmit/reassembly
   state machines, in-process loopback integration tests, ASan+UBSan and TSan
   builds, format check, release-voice check.
2. Reliable delivery proven under seeded loss, duplication and reordering
   (filter hook, O-002): every message delivered to the application exactly
   once, payload verified, run drains to completion after the generator
   stops, memory bounded by configured limits.
3. Invariance: refactored and original builds agree on a fixed-count
   unreliable-free loopback run (S2); instance count, thread count of the test
   harness, and shuffled input order do not change the delivered set.
4. `mdp_peer` runs every P3 scenario shape (1:1, N:1, 1:N, N:N; uni-,
   bi-directional, request-response) from flags, writes CSV/JSON.
5. Findings F-001…F-010 each carry a disposition.
6. Report (S9) with runnable commands and their outputs.

## Open items on this phase

[../open_questions/](../open_questions/).
