# Reliability

What was lost, retransmitted, duplicated, reordered or left undelivered, in datagrams and in messages.

A datagram is the unit on the wire; a message is the application's `send()`, which is one datagram or several blocks. Both levels are counted. A message the library gave up (`timeout`) or whose peer restarted before confirming it has an **unknown outcome**: the peer may or may not have received it, and a run that has one is not clean.

### `datagrams_lost`

Datagrams sent and not received, in a run where every instance is observed: $\sum \text{tx\_packets} - \sum \text{rx\_packets}$ per class (data, confirmation, heartbeat), over all instances of a closed loopback run. It is never negative unless a fault filter duplicates datagrams on receipt (the network does not invent datagrams; a datagram duplicated on the way out is counted at the sender). Without fault injection no data datagram is lost on loopback with an ample receive buffer; the difference in the service classes is the confirmations and heartbeats still in flight when an instance stopped. Datagrams a fault filter drops are counted separately (`filter_tx_dropped` before sending, `filter_rx_dropped` on receipt) and are not in `tx_packets`. Drops in the kernel's socket buffer are [not visible to the library](10-kernel.md).

- **Unit:** datagrams
- **Measured:** library (all instances of the run); `filter_tx_dropped`, `filter_rx_dropped` for injected loss
- **Names:** `tx_packets`, `rx_packets`, `tx_data_packets`, `rx_data_packets`, `tx_confirmation_packets`, `rx_confirmation_packets`, `tx_heartbeat_packets`, `rx_heartbeat_packets`, `filter_tx_dropped`, `filter_rx_dropped`
- **Status:** available
- **Cost:** none beyond the counters the library keeps
- **Check:** `wire_conservation`, `packet_classes_sum`

### `datagrams_retransmitted`

Data datagrams sent again: `retransmissions_data` (also in `tx_data_packets`); `blocks_retransmitted` for the block datagrams of larger messages (a subset of `blocks_sent` and of `retransmissions_data`); `retransmissions_confirmation` counts confirmation entries sent again, not datagrams. The counters count what left the packet filter, so a retransmission the filter drops is not in them; `tx_decided_retransmission_packets` counts the retransmissions the sender decided on, before the filter (see [recovery](06-recovery.md) and [protocol overhead](07-protocol-overhead.md)).

- **Unit:** datagrams
- **Measured:** library
- **Names:** `retransmissions_data`, `blocks_retransmitted`, `blocks_sent`, `retransmissions_confirmation`, `tx_data_packets`, `tx_decided_retransmission_packets`
- **Status:** available
- **Cost:** none beyond the counters the library keeps
- **Check:** `retransmission_counters_ordered`, `decided_counters_consistent`

### `datagrams_duplicated`

Datagrams that arrived more than once at the receiver: `duplicates_dropped` (data messages dropped as repeats, their confirmation repeated) and `blocks_duplicate` (blocks already present). Together with `stale_dropped` (the watermark had passed them) and `rx_queue_full` they are among the data datagrams received. `filter_duplicated` is what a fault filter duplicated, the injected cause.

- **Unit:** datagrams
- **Measured:** library
- **Names:** `duplicates_dropped`, `blocks_duplicate`, `stale_dropped`, `rx_queue_full`, `filter_duplicated`, `rx_data_packets`
- **Status:** available
- **Cost:** none beyond the counters the library keeps
- **Check:** `receive_side_counters_bounded`

### `datagrams_reordered`

New data messages that arrived with an id below the highest seen: `reordered_seen`. A retransmission that fills a gap counts too. The distance of each is the highest id seen minus its id (at least 1), kept as the distribution `reorder_distance` with `recovery_histograms=true` ([recovery](06-recovery.md)): one sample per reordered message, so its count is `reordered_seen`.

- **Unit:** datagrams (the count); message ids (the distance)
- **Measured:** library
- **Names:** `reordered_seen`, `reorder_distance`
- **Status:** available
- **Cost:** none beyond the counters the library keeps; one histogram insertion per reordered message with `recovery_histograms` on
- **Check:** `receive_side_counters_bounded`, `reorder_distance_consistent`

### `datagrams_malformed`

Datagrams received that failed validation, by reason, each with exactly one reason: `rx_malformed_packets` is the sum of the `malformed_*` counters. They are dropped, never confirmed and never delivered.

- **Unit:** datagrams
- **Measured:** library
- **Names:** `rx_malformed_packets`, `rx_malformed_bytes`, `malformed_checksum`, `malformed_short_header`, `malformed_flags`, `rx_other_packets`
- **Status:** available
- **Cost:** none beyond the counters the library keeps
- **Check:** `packet_classes_sum`, `wire_conservation`

### `messages_given_up`

Messages with an unknown outcome: given up after the retransmission limit (`messages_timed_out`, `tx_timed_out` for load messages) or ended because the peer started a new run (`messages_peer_restarted`, `tx_peer_restarted`); a message ended because the path to the peer cannot carry a datagram (`messages_datagram_exceeds_mtu`) is given up too and counts with the timeouts at the application (`tx_timed_out`). A message a closing peer refused (`messages_refused_by_peer`, `tx_refused`) was not delivered, and the sender knows it; it is an outcome of its own, counted next to the others, and also makes the run not clean. Any of them makes the run not clean and its exit status not 0. After the drain: messages sent = confirmed + given up + ended by restart, with nothing outstanding.

- **Unit:** messages
- **Measured:** library; peer
- **Names:** `messages_timed_out`, `messages_peer_restarted`, `tx_timed_out`, `tx_peer_restarted`, `tx_messages`, `tx_confirmed`, `pending_transmissions`
- **Status:** available
- **Cost:** none beyond the counters the library keeps
- **Check:** `message_conservation`, `given_up_is_not_clean`

### `messages_missing`

Sequence numbers of the peer's test messages that never arrived, up to the announced end of the stream (else up to the highest seen): `rx_missing`, per source in `sources`. Needs the verification; it is the receiver's view of an undelivered message and is 0 in a clean run.

- **Unit:** messages
- **Measured:** peer (receiver)
- **Names:** `rx_missing`, `rx_sources`, `rx_sources_ended`
- **Status:** available
- **Cost:** a bitmap per source in the peer's verifier
- **Check:** `exactly_once`

### `messages_duplicated_to_application`

Good messages the receiving application got more than once: `rx_duplicates`, per source in `sources`. Delivery is exactly once: 0 in a clean run.

- **Unit:** messages
- **Measured:** peer (receiver)
- **Names:** `rx_duplicates`, `rx_mismatches`, `delivered_digest`
- **Status:** available
- **Cost:** a bitmap per source in the peer's verifier
- **Check:** `exactly_once`
