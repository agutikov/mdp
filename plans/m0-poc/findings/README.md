# Findings

Read-only audit of the original code (tag `mdp-original`, see Q-004), taken
from reading `src/mdp/mdp.cc` and `src/peer/main.cc`. **Status of every row is
in the table.** P1-S1 turns each into *confirmed (witness)* or *refuted (probe)*.
Kind is one of: bug, unfinished feature, design limit, performance. A finding
is not a requirement; the stage briefs say what is built.

| Id | Topic | Kind | Status |
| --- | --- | --- | --- |
| [F-001](F-001-watermark-stub.md) | Watermark uses max, not min-pending | bug | confirmed (`tools/witnesses/F-001`) |
| [F-002](F-002-no-data-retransmit.md) | Data is never retransmitted | unfinished feature | suspected |
| [F-003](F-003-no-delivery-queue.md) | Received messages are dropped, not queued | unfinished feature | suspected |
| [F-004](F-004-single-packet-only.md) | Only single-packet messages | unfinished feature | suspected |
| [F-005](F-005-unchecked-lengths.md) | Sizes from the wire are not checked against bytes received | bug | confirmed (`tools/witnesses/F-005`) |
| [F-006](F-006-global-state.md) | Process-global state; load generator inside the library | design limit | suspected |
| [F-007](F-007-peer-lifecycle.md) | Peers never removed; created by any packet | design limit | suspected |
| [F-008](F-008-sender-loop.md) | Sender thread sleeps 1 ms when idle; error handling spins | performance | suspected |
| [F-009](F-009-wire-format.md) | Host-endian header, unused CRC, no version | design limit | suspected |
| [F-010](F-010-confirmation-queue.md) | Confirmation bookkeeping quirks | design limit | suspected |
