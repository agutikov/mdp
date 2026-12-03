# Stability

Whether the rate holds: its variance over the run, stalls, and the fairness between peers.

All three come from the time series of the library's counters (one row per sampling interval) or from per-source counts, not from one number over the window.

### `throughput_variance`

Coefficient of variation of the rate per sampling interval: with $r_i = \Delta c_i / \Delta t_i$ the rate of a counter in interval $i$ (for instance `tx_packets` or `messages_delivered`), $\mathrm{CV} = \sigma(r) / \mu(r)$. It needs counters that never decrease, time that increases, and interval deltas that add up to the final count; a time series that fails this has no variance.

- **Unit:** ratio (dimensionless)
The collectors compute it from the peer's CSV (`tx_packets_cv`, `rx_packets_cv`, `messages_delivered_cv`, `intervals`); a counter that goes backwards, a time that does not increase, or a counter that never advanced has no variance (unavailable, not 0).

- **Measured:** library (CSV time series), computed by the collectors
- **Names:** `tx_packets`, `rx_packets`, `messages_delivered`, `tx_packets_cv`, `rx_packets_cv`, `messages_delivered_cv`, `intervals`
- **Status:** available
- **Cost:** a CSV row per sampling interval
- **Check:** `timeseries_conservation`, `stability_figures_consistent`

### `stalls`

Intervals in which a counter made no progress while work was pending: $\Delta\text{rx\_packets} = 0$ and $\Delta\text{tx\_packets} = 0$ with `pending_transmissions` above 0 at both ends of the interval. Their count (`stall_intervals`) and the longest run of consecutive ones (`longest_stall_ms`).

- **Unit:** intervals; milliseconds
- **Measured:** library (CSV time series), computed by the collectors
- **Names:** `tx_packets`, `rx_packets`, `pending_transmissions`, `stall_intervals`, `longest_stall_ms`
- **Status:** available
- **Cost:** a CSV row per sampling interval
- **Check:** `timeseries_conservation`, `stability_figures_consistent`

### `per_peer_fairness`

Jain's index of the per-source counts $x_1 \dots x_n$ of messages one receiver got from $n$ senders: $J = (\sum x_i)^2 / (n \sum x_i^2)$. It lies in $[1/n, 1]$, is 1 when every source got the same count, and is $1/n$ when one source got everything. Over equal counts of equal senders that all completed it is exactly 1.

- **Unit:** index (1/n to 1)
- **Measured:** peer (receiver, the `sources` array of the summary)
- **Names:** `rx_sources`, `rx_verified`
- **Status:** available
- **Cost:** a counter per source in the peer's verifier
- **Check:** `fairness_jain_bounds`
