# Protocol overhead

The bytes on the wire that are not first transmissions of the application's payload: headers, confirmations, heartbeats and retransmissions.

The bytes the library sent split into disjoint parts:

$$ \text{tx\_bytes} \;=\; \underbrace{P_\text{first}}_{\text{first-sent payload}} + \underbrace{P_\text{retx}}_{\text{retransmitted payload}} + \underbrace{H \cdot \text{tx\_data\_packets}}_{\text{data headers}} + \text{tx\_confirmation\_bytes} + \text{tx\_heartbeat\_bytes} $$

with $P_\text{first} + P_\text{retx} = \text{tx\_data\_bytes} - H\cdot\text{tx\_data\_packets}$ the payload bytes of all data datagrams. The overhead is everything but the first-sent payload:

$$ \text{overhead} \;=\; \frac{H\cdot\text{tx\_data\_packets} + \text{tx\_confirmation\_bytes} + \text{tx\_heartbeat\_bytes} + P_\text{retx}}{\text{tx\_bytes}} \;=\; 1 - \frac{P_\text{first}}{\text{tx\_bytes}} $$

The packet classes are the ones the library counts (data, confirmation, heartbeat; see [statistics.md](../statistics.md)). Known answer: in a run without retransmission and without faults the payload bytes on the wire equal the payload bytes the application sent, plus the peer's end-of-stream markers (56 bytes each), and the data datagrams number $\sum \lceil s / \text{block\_size} \rceil$ over the message sizes $s$.

### `header_overhead`

Share of the bytes sent that are data datagram headers: $H \cdot \text{tx\_data\_packets} / \text{tx\_bytes}$. The headers of confirmations and heartbeats are in their own parts.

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

where both are counted where the library decides to send, before any packet filter, so that a datagram a fault filter drops still counts as sent and a retransmission it drops still counts as retransmitted. A datagram a fault filter duplicates is a copy of one the library decided to send: it is neither a retransmission nor another decision to send. The library's counters (`tx_data_bytes`, `retransmissions_data`) count what left the filter, so the definition holds on them only when no filter dropped or duplicated anything (`filter_tx_dropped` and `filter_duplicated` are 0), as with loss made by the network or by `tc netem`. The peer's field `retransmitted_bytes_share` is the first-sent bytes subtracted from `tx_data_bytes`, so it also counts the datagrams a fault filter duplicated as retransmissions, which the definition does not; and it is **wrong when the peer's own fault flags drop or duplicate datagrams** (a dropped first transmission cancels a retransmission, so the share reads near zero) and is not quoted from such runs. The retransmitted bytes are not exported by the library, only the number of datagrams.

The check holds the peer's field between the least and the most that `retransmissions_data` datagrams can carry (each at least a header and one byte, the other data datagrams keeping at least that much); the numbers of a run with the peer's own drop filter, where the field is near zero while a tenth of the blocks were retransmitted, violate it. The check is applied to runs without fault flags.

- **Unit:** share (0 to 1)
- **Measured:** peer (`retransmitted_bytes_share`); library (the counters, packets only)
- **Names:** `retransmitted_bytes_share`, `retransmissions_data`, `tx_data_packets`, `tx_data_bytes`, `filter_tx_dropped`, `filter_duplicated`
- **Status:** partly
- **Missing:** retransmitted bytes and bytes sent counted in the library before the packet filter; until then the figure is right only without the peer's fault flags
- **Cost:** none beyond the counters the library keeps
- **Check:** `retransmitted_share_peer_field`, `predicate_retransmitted_share`
- **Headline:** yes

### `protocol_overhead`

The total: $1 - P_\text{first} / \text{tx\_bytes}$, the sum of the four parts above. Without retransmission it is $(H\cdot\text{tx\_data\_packets} + \text{tx\_confirmation\_bytes} + \text{tx\_heartbeat\_bytes}) / \text{tx\_bytes}$ and is available; with retransmission the retransmitted payload bytes are missing.

- **Unit:** share (0 to 1)
- **Measured:** library
- **Names:** `tx_bytes`, `tx_data_bytes`, `tx_data_packets`, `tx_confirmation_bytes`, `tx_heartbeat_bytes`
- **Status:** partly
- **Missing:** the retransmitted payload bytes, counted in the library
- **Cost:** none beyond the counters the library keeps
- **Check:** `overhead_decomposition`, `payload_bytes_identity`
