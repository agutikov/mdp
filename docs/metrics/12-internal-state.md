# Internal state

The amount of state the library holds now: pending transmissions, pending confirmations, incomplete messages, delivery queue, and the two watermarks.

These are gauges ([statistics.md](../statistics.md)), read in every snapshot and in every row of the time series. The instance gauges are the sums over the peers. After a completed drain nothing is pending, incomplete or queued.

### `pending_transmissions`

Sent messages waiting for a confirmation of receipt. 0 once every message sent is confirmed, given up or ended by a restart.

- **Unit:** messages
- **Measured:** library (peer and instance)
- **Names:** `pending_transmissions`
- **Status:** available
- **Cost:** a gauge the library keeps anyway, read under its lock or mirrored by the thread that changes it
- **Check:** `gauges_sum_over_peers`, `drained_gauges_zero`, `message_conservation`

### `pending_confirmations`

Confirmation entries the instance owes a peer: not yet passed by the peer's watermark, or delivered entries still repeated. It is **not** 0 after a drain (entries are kept until the peer's watermark passes them); it never exceeds the data datagrams received.

- **Unit:** entries
- **Measured:** library (peer and instance)
- **Names:** `pending_confirmations`, `messages_received`
- **Status:** available
- **Cost:** a gauge the library keeps anyway, read under its lock or mirrored by the thread that changes it
- **Check:** `gauges_sum_over_peers`, `drained_gauges_zero`

### `incomplete_messages`

Messages received in part (blocks of a larger message) and not complete. 0 after the drain. Bounded by `max_incomplete_messages`.

- **Unit:** messages
- **Measured:** library (peer and instance)
- **Names:** `incomplete_messages`, `max_incomplete_messages`
- **Status:** available
- **Cost:** a gauge the library keeps anyway, read under its lock or mirrored by the thread that changes it
- **Check:** `gauges_sum_over_peers`, `drained_gauges_zero`

### `reassembly_bytes`

Memory held by the incomplete messages; see [resources](08-resources.md#reassembly_memory). 0 after the drain, never above `max_reassembly_bytes`.

- **Unit:** bytes
- **Measured:** library (peer and instance)
- **Names:** `reassembly_bytes`, `max_reassembly_bytes`
- **Status:** available
- **Cost:** a gauge the library keeps anyway, read under its lock or mirrored by the thread that changes it
- **Check:** `gauges_sum_over_peers`, `drained_gauges_zero`, `reassembly_within_limit`

### `delivery_queue_length`

Received messages waiting for the application to call `receive()`. 0 after the drain; bounded by the configured queue limit, beyond which data is dropped unconfirmed (`rx_queue_full`).

- **Unit:** messages
- **Measured:** library (peer and instance)
- **Names:** `delivery_queue_length`, `rx_queue_full`
- **Status:** available
- **Cost:** a gauge the library keeps anyway, read under its lock or mirrored by the thread that changes it
- **Check:** `gauges_sum_over_peers`, `drained_gauges_zero`

### `ccmid`

The watermark this instance announces to the peer (`complete_confirmed_msg_id`): every message id up to it is confirmed by the peer, given up or refused. It only grows.

- **Unit:** message id
- **Measured:** library (per peer)
- **Names:** `ccmid`
- **Status:** available
- **Cost:** a gauge the library keeps anyway, read under its lock or mirrored by the thread that changes it
- **Check:** `watermark_order`

### `pccmid`

The watermark the peer announced to this instance (`peers_complete_confirmed_msg_id`): the peer's own `ccmid` as last heard. It only grows and is never ahead of the value the peer holds: `pccmid` of one side is at most `ccmid` of the other.

- **Unit:** message id
- **Measured:** library (per peer)
- **Names:** `pccmid`, `ccmid`
- **Status:** available
- **Cost:** a gauge the library keeps anyway, read under its lock or mirrored by the thread that changes it
- **Check:** `watermark_order`
