# Q-014 — Delivered means received by the peer's library: one confirmation per message

**Decision.** The owner's ruling R-24 (O-036): "yes, remove it, received_by_peer
is delivered". The reason, in the owner's words: unlike the kernel TCP/IP stack,
which confirms what is in the kernel socket buffer, "MDP confirms when message
is already in application memory, we would not lose it without a bug, crash or
restart, so it is "delivered" to the application. Delivering from library to
application doesn't make sense because it is already part of processing";
reading and processing every message is the application's responsibility. With
R-21: "delivered" means the sender may release the message buffer; what
delivery means beyond that belongs to the application's protocol.

**What changes** (built in P5 as work item W-4 of
[../protocol-goals.md](../protocol-goals.md), measured on the Q-013 workload;
until then code and docs describe two confirmations):

- **Wire**: the entry `0x08` (the application took the message) leaves the
  protocol. One confirmation per message: `0x40` (whole message) or the blocks
  bitmap.
- **Receiver**: no delivered entries, no repeats; `receive()` sends nothing.
- **Sender**: a message is finished at its confirmation; no awaiting records,
  no second deadline.
- **API**: the event and state `received_by_peer` are renamed `delivered`;
  `delivered_by_peer` and `delivery_timeout` are removed; the configuration keys
  `delivered_repeats` and `delivery_timeout` are removed; statistics fields that
  count delivered entries are removed (schema version raised); docs follow. No
  backward compatibility (one user).
- **Incarnations** (Q-008): the clause "those waiting for a delivered
  confirmation end as `delivery_timeout`" lapses.
- **Stopping**: the stop sequence (W-17, stage
  [P2-S5c](../m0-poc/p2-metrics/s5c-stop-sequence.md)) keeps the promise at
  shutdown: what was confirmed reaches `receive()` unless the application does
  not take it in time.

**Supersedes**: the second entry type of O-003, O-025 (bounded delivered
repeats), O-032 (keep 5 repeats); the open question `delivered-best-effort`
closes when this is built.

**Why.** R-21, R-24, and the cost measured in P1a-A2: the repeats alone cost
39 % goodput and 270-350 MiB of receiver memory at 0.33 M msg/s
([../m0-poc/open_questions/throughput-gap.md](../m0-poc/open_questions/throughput-gap.md));
removing the second confirmation also removes the sender's awaiting records
(two tree nodes per message for up to 60 s) and 8 bytes per message on the wire.

**Applies to.** P5 (W-4), P2-S2 (no stamp for the removed event), the docs and
the statistics schema when built. The metric catalogue (P2-S1, `docs/metrics/02-goodput.md`) defines `messages_confirmed_received` and `messages_delivered_by_peer` on the current names; when this is built the second is removed, the first is renamed `delivered`, and the catalogue is rewritten with it.
