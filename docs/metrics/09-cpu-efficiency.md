# CPU efficiency

CPU spent per message and per byte, per request, and per core: how much processor a unit of work costs.

CPU time is that of the whole process (user plus system) over the window, divided by the work in the same window.

### `cpu_ns_per_message`

$(U + S)_\text{window} / (N_\text{sent} + N_\text{received})$: process CPU nanoseconds per message sent plus message received. A message is one `send()` or one `receive()` of the application, not a datagram.

- **Unit:** nanoseconds per message
- **Measured:** peer
- **Names:** `cpu_ns_per_msg`
- **Status:** available
- **Cost:** one `getrusage` call at each end of the window
- **Check:** `cpu_per_msg_per_byte`

### `cpu_ns_per_payload_byte`

$(U + S)_\text{window} / (B_\text{sent} + B_\text{received})$ over payload bytes. It shares its numerator with `cpu_ns_per_message`, so for messages of one size $s$ the ratio of the two is $s$.

- **Unit:** nanoseconds per byte
- **Measured:** peer
- **Names:** `cpu_ns_per_byte`, `cpu_ns_per_msg`
- **Status:** available
- **Cost:** as `cpu_ns_per_message`
- **Check:** `cpu_per_msg_per_byte`

### `cpu_per_request`

CPU of a process per completed request, at the requester and at the responder separately: $(U + S)_\text{window} / N_\text{requests}$. The field the peer exports divides by the messages handled (sent plus received), not by requests.

- **Unit:** nanoseconds per request
- **Measured:** peer (both ends)
- **Names:** `cpu_ns_per_msg`, `responses_received`
- **Status:** partly
- **Missing:** a field that divides the window's CPU by completed requests
- **Cost:** as `cpu_ns_per_message`
- **Check:** `cpu_per_msg_per_byte`
- **Headline:** yes

### `messages_per_s_per_core`

Messages per second per core used: $(N / T) / ((U + S)_\text{window} / T)$, which is $N / (U + S)_\text{window}$, the inverse of CPU per message.

- **Unit:** messages per CPU second
- **Measured:** peer
- **Names:** none
- **Status:** not available
- **Missing:** the CPU of the window as a field (the summary has only the ratio to messages and the CPU of the whole run)
- **Cost:** as `cpu_ns_per_message`
- **Check:** `predicate_efficiency_figures`

### `cycles_per_message`

Processor cycles per message and per payload byte, and instructions per message: counters of the hardware (`cycles`, `instructions`) over the window, divided by the same work as above.

- **Unit:** cycles per message; cycles per byte; instructions per message
- **Measured:** external (hardware counters, where the host permits them)
- **Names:** none
- **Status:** not available
- **Missing:** a collector of hardware counters; when the host does not permit them the figure is reported unavailable with the reason
- **Cost:** hardware counters on the process while measuring
- **Check:** `predicate_efficiency_figures`
