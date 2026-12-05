# Recovery

How long a loss takes to repair and how many tries it needs: retransmission latency, retry count, recovery time after a burst of loss or an outage.

The library measures them at the sender from the moments it already reads, with `recovery_histograms=true` (off by default: nothing is tracked or stored with it off; about 20 KiB per peer and as much for the instance). Each is a distribution in the `recovery` section of the statistics (see [statistics.md](../statistics.md#recovery)), per peer and for the instance, with the summary fields of [tail latency](04-tail-latency.md): samples, sum, p50, p95, p99, p99.9 and maximum; values below 8 are exact, larger ones are within the histogram's bound. The sender cannot see a loss, only that a confirmation did not come: a datagram that is sent again is a datagram that is *presumed* lost, and the time of its first transmission is the time of the loss.

The expected values of each metric are computed from the retransmission timeout $r$ (`packet_retransmission_timeout`) and the back-off: the $k$-th transmission of a datagram is followed by a wait of $r \cdot 2^{\min(k,6)}$ (6: the default of `max_backoff_doublings`, which the runs and tests keep), so its $j$-th retransmission goes out no sooner than $r \cdot (2^j - 1)$ after its first transmission. `tests/test_recovery.cc` drives the sender's window with a fake clock and a scripted packet filter through pairs of instances, and asserts these values (counts and conservation exactly, times as bounds from $r$); `tests/metrics/run_metrics.py` applies the checks below to loopback runs of `mdp_peer` that use the scripted faults of [the peer](../peer.md#faults) (`--script`, `--outage`).

### `retransmission_latency`

Time from the transmission of a datagram to the retransmission that replaces it: $t_{\text{retx}} - t_{\text{tx}}$, one sample for every data datagram sent again (the blocks of a larger message each). It is at least the retransmission timeout in force, $r \cdot 2^{\min(k-1,6)}$ for the $k$-th retransmission, and within the run. The instants are those of the sender's round that decides to send, before the packet filter.

- **Unit:** nanoseconds
- **Measured:** library (the sender)
- **Names:** `retransmission_latency`, `recovery_histograms`, `tx_decided_retransmission_packets`, `packet_retransmission_timeout`
- **Status:** available
- **Cost:** one histogram insertion per retransmission, a few relaxed atomic additions; nothing with `recovery_histograms` off
- **Check:** `retransmission_latency_bound`

### `retry_count`

How many times each message was retransmitted, as a distribution $\{k : n_k\}$ (messages retransmitted $k$ times); for a message of blocks, the retransmissions of all its blocks, and `block_retry_count` is the distribution per block. It covers every message that reached an outcome at the sender (confirmed, given up, ended by a restart or by a path that cannot carry a datagram), so $\sum n_k$ is $N_\text{confirmed} + N_\text{timed out} + N_\text{restarted} + N_\text{mtu}$ and, with nothing pending after the drain, $\sum k\, n_k = $ `tx_decided_retransmission_packets`: the retransmissions decided, counted before the packet filter, so that one the filter drops is a retry of its message.

- **Unit:** retransmissions per message; retransmissions per block
- **Measured:** library (the sender)
- **Names:** `retry_count`, `block_retry_count`, `retransmissions_data`, `tx_decided_retransmission_packets`, `messages_confirmed_received`, `messages_timed_out`, `messages_peer_restarted`, `messages_datagram_exceeds_mtu`, `messages_refused_by_peer`
- **Status:** available
- **Cost:** one histogram insertion per message that ends, one per block of a larger message
- **Check:** `retry_count_conservation`, `library_message_conservation`

### `recovery_time`

Time from the first lost datagram of a loss event (a burst, an outage) to the moment the last gap it opened is closed, measured at the sender from its events: $t_{\text{last gap closed}} - t_{\text{first loss}}$. An episode begins at the first transmission of the first datagram that has to be sent again and ends with the confirmation after which no message with a retransmission is pending; losses that overlap in time are one episode. It is at least one retransmission timeout and within the run; an outage of length $T$ ends no sooner than $T$ after it began, and for $r \cdot (2^{k-1} - 1) < T \le r \cdot (2^k - 1)$ every datagram is sent again $k$ times and the recovery time is at least $r \cdot (2^k - 1)$. An episode in which a message was given up or ended by a restart has no recovery time: it is counted in `episodes_unrecovered`. Without a retransmission there is no episode.

- **Unit:** nanoseconds
- **Measured:** library (the sender)
- **Names:** `recovery_time`, `episodes_unrecovered`, `tx_decided_retransmission_packets`, `packet_retransmission_timeout`
- **Status:** available
- **Cost:** a count and an instant per message that has a retransmission pending, one histogram insertion per episode
- **Check:** `recovery_time_bounds`

### `request_recovery_time`

For a request/response run with a scripted burst or outage: time from the last datagram the peer's fault filter dropped to the completion of the latest request that took a retransmission timeout or more, $t_{\text{last completion}} - t_{\text{last drop}}$. A request cannot take a timeout without one of its datagrams having been sent again, so those are the requests the loss hit. Not negative; when positive it is not less than half a typical round trip (a request cannot complete faster than it travels). It is measured only with a script or an outage, because with random loss no drop ends a burst: `request_recovery_known` says whether the value is a measurement.

- **Unit:** milliseconds
- **Measured:** peer (requester)
- **Names:** `request_recovery_ms`, `request_recovery_known`, `rtt_us_p50`, `rtt_us_max`
- **Status:** available
- **Cost:** one comparison per completed request
- **Check:** `request_recovery_time`
- **Headline:** yes

### `spurious_retransmissions`

Retransmissions of data that had in fact arrived (its confirmation was lost or late, or the original was only delayed). The sender cannot tell: a confirmation of the original and one of the retransmission look alike, and telling them apart would need a field the protocol does not carry. The receiver can: data that arrives for a message it already has is `duplicates_dropped`, and data that arrives at or below the watermark the sender announced (the original that came after the resend was confirmed) is `stale_dropped`. Together, less the copies the sender's fault filter made (`filter_duplicated`, since a copy is not a retransmission), they are the spurious retransmissions that reached the receiver. They cannot exceed what the other side resent and copied.

- **Unit:** datagrams
- **Measured:** library (the receiver, and the sender's `filter_duplicated`)
- **Names:** `duplicates_dropped`, `stale_dropped`, `filter_duplicated`, `tx_decided_retransmission_packets`
- **Status:** available
- **Cost:** none beyond the counters the library keeps
- **Check:** `late_copies_bounded`, `receive_side_counters_bounded`
