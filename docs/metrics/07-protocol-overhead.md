# Protocol overhead

The bytes on the wire that are not first transmissions of the application's payload: headers, confirmations, heartbeats and retransmissions.

The bytes the library sent split into disjoint parts:

$$ \text{tx\_bytes} \;=\; \underbrace{P_\text{first}}_{\text{first-sent payload}} + \underbrace{P_\text{retx}}_{\text{retransmitted payload}} + \underbrace{H \cdot \text{tx\_data\_packets}}_{\text{data headers}} + \text{tx\_confirmation\_bytes} + \text{tx\_heartbeat\_bytes} $$

with $P_\text{first} + P_\text{retx} = \text{tx\_data\_bytes} - H\cdot\text{tx\_data\_packets}$ the payload bytes of all data datagrams. The overhead is everything but the first-sent payload:

$$ \text{overhead} \;=\; \frac{H\cdot\text{tx\_data\_packets} + \text{tx\_confirmation\_bytes} + \text{tx\_heartbeat\_bytes} + P_\text{retx}}{\text{tx\_bytes}} \;=\; 1 - \frac{P_\text{first}}{\text{tx\_bytes}} $$

The packet classes are the ones the library counts (data, confirmation, heartbeat; see [statistics.md](../statistics.md)). Known answer: in a run without retransmission and without faults the payload bytes on the wire equal the payload bytes the application sent, plus the peer's end-of-stream markers (56 bytes each), and the data datagrams number $\sum \lceil s / \text{block\_size} \rceil$ over the message sizes $s$.

### `header_overhead`

Share of the bytes sent that are data datagram headers: $H \cdot \text{tx\_data\_packets} / \text{tx\_bytes}$. The headers of confirmations and heartbeats are in their own parts; the closing notices of a context that is stopping (`tx_closing_bytes`) are the last part of `tx_bytes`.

- **Unit:** share (0 to 1)
- **Measured:** library
- **Names:** `tx_data_packets`, `tx_bytes`, `block_size`
- **Status:** available
- **Cost:** none beyond the counters the library keeps
- **Check:** `overhead_decomposition`, `payload_bytes_identity`

### `confirmation_overhead`

Share of the bytes sent that are confirmation datagrams: $\text{tx\_confirmation\_bytes} / \text{tx\_bytes}$.

- **Unit:** share (0 to 1)
- **Measured:** library
- **Names:** `tx_confirmation_bytes`, `tx_confirmation_packets`, `tx_bytes`
- **Status:** available
- **Cost:** none beyond the counters the library keeps
- **Check:** `overhead_decomposition`

### `heartbeat_overhead`

Share of the bytes sent that are heartbeat datagrams: $\text{tx\_heartbeat\_bytes} / \text{tx\_bytes}$.

- **Unit:** share (0 to 1)
- **Measured:** library
- **Names:** `tx_heartbeat_bytes`, `tx_heartbeat_packets`, `tx_bytes`
- **Status:** available
- **Cost:** none beyond the counters the library keeps
- **Check:** `overhead_decomposition`

### `retransmitted_share`

Retransmitted bytes over the datagram bytes sent: the retransmitted data datagrams (header included) divided by all datagram bytes the library decided to send,

$$ \text{retransmitted share} \;=\; \frac{R_\text{bytes}}{\text{bytes sent}} $$

where both are counted where the library decides to send, before any packet filter, so that a datagram a fault filter drops still counts as sent and a retransmission it drops still counts as retransmitted. A datagram a fault filter duplicates is a copy of one the library decided to send: it is neither a retransmission nor another decision to send. The library keeps exactly these counters: `tx_decided_bytes` and `tx_decided_retransmission_bytes` (and the datagram counts `tx_decided_packets`, `tx_decided_retransmission_packets`), taken when the sender prepares a datagram. The counters `tx_data_bytes` and `retransmissions_data` count what left the filter and equal them only when the filter dropped and duplicated nothing, as with loss made by the network or by `tc netem`; the peer's field `retransmitted_bytes_share` is the ratio of the decided counters, whatever the peer's own fault flags do.

The check `retransmitted_share_peer_field` holds the peer's field to that ratio exactly in every run, those with the peer's fault flags included (the drop runs of the scenarios are where a share counted after the filter reads near zero); `decided_counters_consistent` holds the counters themselves: the datagrams sent are the decided ones less those the filter dropped plus those it duplicated, and without a filter they are equal.

- **Unit:** share (0 to 1)
- **Measured:** library (the counters); peer (`retransmitted_bytes_share`, their ratio)
- **Names:** `retransmitted_bytes_share`, `tx_decided_bytes`, `tx_decided_retransmission_bytes`, `tx_decided_packets`, `tx_decided_retransmission_packets`, `filter_tx_dropped`, `filter_duplicated`
- **Status:** available
- **Cost:** four relaxed counter additions per datagram prepared
- **Check:** `retransmitted_share_peer_field`, `decided_counters_consistent`, `predicate_retransmitted_share`
- **Headline:** yes

### `protocol_overhead`

The total: $1 - P_\text{first} / \text{tx\_bytes}$, the sum of the four parts above. Without a packet filter between the decision and the kernel, the retransmitted payload is $P_\text{retx} = \text{tx\_decided\_retransmission\_bytes} - H\cdot\text{tx\_decided\_retransmission\_packets}$ and the figure is complete; with the library's fault filter the sent counters and the decided counters differ by what the filter dropped and duplicated, and the parts are taken from the decided ones.

- **Unit:** share (0 to 1)
- **Measured:** library
- **Names:** `tx_bytes`, `tx_data_bytes`, `tx_data_packets`, `tx_confirmation_bytes`, `tx_heartbeat_bytes`, `tx_decided_retransmission_bytes`, `tx_decided_retransmission_packets`
- **Status:** available
- **Cost:** none beyond the counters the library keeps
- **Check:** `overhead_decomposition`, `payload_bytes_identity`, `decided_counters_consistent`
