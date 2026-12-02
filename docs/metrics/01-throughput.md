# Throughput

Rates on the wire and of messages, over the window: what moves, whether or not it was useful.

Throughput counts what was sent or received. It says nothing about whether the receiving application got a message intact and once; that is [goodput](02-goodput.md). A rate that is quoted without that verification is a wire rate.

### `tx_packets_per_s`

Datagrams the library handed to the kernel per second: $\Delta\text{tx\_packets} / T$. Retransmissions, confirmations, heartbeats and datagrams a fault filter duplicated are in it; datagrams a fault filter dropped before sending are not.

- **Unit:** datagrams per second
- **Measured:** peer (rate over the window); library (`tx_packets`, any interval from the time series)
- **Names:** `tx_packets_per_s`, `tx_packets`
- **Status:** available
- **Cost:** none beyond the counters the library keeps
- **Check:** `packet_classes_sum`, `rate_matches_counts`

### `rx_packets_per_s`

Datagrams the library received per second: $\Delta\text{rx\_packets} / T$, malformed ones included.

- **Unit:** datagrams per second
- **Measured:** peer (rate over the window); library (`rx_packets`)
- **Names:** `rx_packets_per_s`, `rx_packets`
- **Status:** available
- **Cost:** none beyond the counters the library keeps
- **Check:** `packet_classes_sum`, `rate_matches_counts`

### `tx_bytes_per_s`

Datagram bytes sent per second, headers included: $\Delta\text{tx\_bytes} / T$.

- **Unit:** bytes per second
- **Measured:** library (`tx_bytes`, from the time series of two samples)
- **Names:** `tx_bytes`
- **Status:** partly
- **Missing:** a summary field; the rate is computed from two samples of the CSV time series
- **Cost:** none beyond the counters the library keeps
- **Check:** `packet_classes_sum`

### `rx_bytes_per_s`

Datagram bytes received per second, headers included: $\Delta\text{rx\_bytes} / T$.

- **Unit:** bytes per second
- **Measured:** library (`rx_bytes`, from the time series of two samples)
- **Names:** `rx_bytes`
- **Status:** partly
- **Missing:** a summary field; the rate is computed from two samples of the CSV time series
- **Cost:** none beyond the counters the library keeps
- **Check:** `packet_classes_sum`

### `messages_per_s`

Application messages per second over the window: $N_\text{msg} / T$, where a message is one `send()` however many datagrams it takes. `messages_sent` and `messages_received` of the library count datagrams (a message of several blocks counts once per block), so they are not this metric. `rate_source` says what is counted: messages received and verified, or messages the peer confirmed.

- **Unit:** messages per second
- **Measured:** peer
- **Names:** `msgs_per_s`, `rate_source`, `window_s`, `rx_verified`, `tx_confirmed`
- **Status:** available
- **Cost:** two reads of the peer's counters, at the start and at the end of the window
- **Check:** `rate_matches_counts`

### `payload_bytes_per_s`

Payload bytes of the application's messages per second over the window: $B_\text{payload} / T$. Gigabytes are $10^9$ bytes; gigabits are $8\times$ that.

- **Unit:** gigabytes per second, gigabits per second
- **Measured:** peer
- **Names:** `payload_gbytes_per_s`, `payload_gbit_per_s`, `window_s`
- **Status:** available
- **Cost:** two reads of the peer's counters, at the start and at the end of the window
- **Check:** `rate_matches_counts`
