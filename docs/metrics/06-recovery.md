# Recovery

How long a loss takes to repair and how many tries it needs: retransmission latency, retry count, recovery time after a burst of loss or an outage.

Today the library counts retransmissions in total ([reliability](05-reliability.md)); the metrics of this page need a time or a distribution per message and are defined here for when they are exported. Each is a function that the checks hold on numbers.

### `retransmission_latency`

Time from the transmission of a datagram to the retransmission that replaces it: $t_{\text{retx}} - t_{\text{tx}}$. It is at least the retransmission timeout in force (`packet_retransmission_timeout`, increased by the back-off) and within the run.

- **Unit:** microseconds
- **Measured:** library (the sender)
- **Names:** none
- **Status:** not available
- **Missing:** the library keeps no transmission time per datagram and no histogram of the gap to the retransmission
- **Cost:** not yet known
- **Check:** `predicate_retransmission_latency_bound`

### `retry_count`

How many times each message was retransmitted, as a distribution $\{k : n_k\}$ (messages retransmitted $k$ times). It covers every message sent, and its total is the retransmissions: $\sum n_k = N_\text{messages}$ and $\sum k\, n_k = \text{retransmissions\_data}$.

- **Unit:** retransmissions per message
- **Measured:** library (the sender)
- **Names:** `retransmissions_data`
- **Status:** partly
- **Missing:** the distribution; only the total number of retransmissions is exported
- **Cost:** not yet known
- **Check:** `predicate_retry_count_conservation`

### `recovery_time`

Time from the first lost datagram of a loss event (a burst, an outage) to the moment the last gap it opened is closed, measured at the sender from its events: $t_{\text{last gap closed}} - t_{\text{first loss}}$. It is 0 when nothing was lost; otherwise at least one retransmission timeout and within the run.

- **Unit:** milliseconds
- **Measured:** library (the sender)
- **Names:** none
- **Status:** not available
- **Missing:** the time of the first loss of an event and the time the last gap closed
- **Cost:** not yet known
- **Check:** `predicate_recovery_time_bounds`

### `request_recovery_time`

For a request/response run with a burst of loss: time from the end of the burst to the completion of the last request the burst hit, $t_{\text{last completion}} - t_{\text{burst end}}$. Not negative; when positive it is not less than half a typical round trip (a request cannot complete faster than it travels).

- **Unit:** milliseconds
- **Measured:** peer (requester)
- **Names:** none
- **Status:** not available
- **Missing:** the peer cannot tell which requests a burst hit; the loss pattern and the completion times are not exported together
- **Cost:** not yet known
- **Check:** `predicate_request_recovery_time`
- **Headline:** yes

### `spurious_retransmissions`

Retransmissions of data that had in fact arrived (the confirmation was lost or late). Visible at the receiver as `duplicates_dropped` and at the sender only if the original is later confirmed; the share of retransmissions that were spurious is not exported.

- **Unit:** datagrams
- **Measured:** library
- **Names:** `duplicates_dropped`
- **Status:** partly
- **Missing:** the sender's count of retransmissions whose original proved delivered
- **Cost:** not yet known
- **Check:** `receive_side_counters_bounded`
