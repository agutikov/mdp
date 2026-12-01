# Findings

Read-only audit of the original code (tag `mdp-original`, see Q-004), taken
from reading `src/mdp/mdp.cc` and `src/peer/main.cc`. **Status of every row:
suspected.** P1-S1 turns each into *confirmed (witness)* or *refuted (probe)*.
A finding is not a requirement; the stage briefs say what is built.

| Id | Topic | Severity | Status |
| --- | --- | --- | --- |
| [F-001](F-001-watermark-stub.md) | Watermark uses max, not min-pending | wrong answer | suspected |
| [F-002](F-002-no-data-retransmit.md) | Data is never retransmitted | missing | suspected |
| [F-003](F-003-no-delivery-queue.md) | Received messages are dropped, not queued | missing | suspected |
| [F-004](F-004-single-packet-only.md) | Only single-packet messages | missing | suspected |
| [F-005](F-005-unchecked-lengths.md) | Sizes from the wire are not checked against bytes received | robustness | suspected |
| [F-006](F-006-global-state.md) | Process-global state; load generator inside the library | structure | suspected |
| [F-007](F-007-peer-lifecycle.md) | Peers never removed; created by any packet | resource | suspected |
| [F-008](F-008-sender-loop.md) | Sender thread sleeps 1 ms when idle; error handling spins | latency | suspected |
| [F-009](F-009-wire-format.md) | Host-endian header, unused CRC, no version | wire | suspected |
| [F-010](F-010-confirmation-queue.md) | Confirmation bookkeeping quirks | correctness | suspected |
