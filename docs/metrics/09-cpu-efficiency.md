# CPU efficiency

CPU spent per message and per byte, per request, and per core: how much processor a unit of work costs.

CPU time is that of the whole process (user plus system) over the window, divided by the work in the same window. The hardware counters of the collectors are taken over the life of the process from the moment they attach, and divided by the work of the whole run (messages sent plus messages received, the peer's own definition), not by a window; the figure says so (`cpu_window_basis`, `basis`).

### `cpu_ns_per_message`

$(U + S)_\text{window} / (N_\text{sent} + N_\text{received})$: process CPU nanoseconds per message sent plus message received. A message is one `send()` or one `receive()` of the application, not a datagram: a responder counts the responses it sends as well as the requests it receives.

- **Unit:** nanoseconds per message
- **Measured:** peer
- **Names:** `cpu_ns_per_msg`
- **Status:** available
- **Cost:** one `getrusage` call at each end of the window
- **Check:** `cpu_per_msg_per_byte`, `cpu_per_message_handled`

### `cpu_ns_per_payload_byte`

$(U + S)_\text{window} / (B_\text{sent} + B_\text{received})$ over payload bytes. It shares its numerator with `cpu_ns_per_message`, so for messages of one size $s$ the ratio of the two is $s$.

- **Unit:** nanoseconds per byte
- **Measured:** peer
- **Names:** `cpu_ns_per_byte`, `cpu_ns_per_msg`
- **Status:** available
- **Cost:** as `cpu_ns_per_message`
- **Check:** `cpu_per_msg_per_byte`

### `cpu_per_request`

CPU of a process per completed request, at the requester and at the responder separately: $(U + S)_\text{window} / N_\text{requests}$. The field the peer exports divides by the messages handled (sent, responses sent and received), which is twice the requests at either end of a request/response run, not by requests.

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
- **Measured:** peer (`cpu_ns_per_msg`), inverted by the collectors
- **Names:** `cpu_ns_per_msg`, `messages_per_cpu_s`
- **Status:** available
- **Cost:** as `cpu_ns_per_message`
- **Check:** `efficiency_figures_consistent`

### `cycles_per_message`

Processor cycles per message and per payload byte, and instructions per message: counters of the hardware (`cycles`, `instructions`, and `cache_misses`) from `perf stat -p`, divided by the same work as above. Where the host does not permit the counters the figures are unavailable, with the reason and the command the owner may run (the collectors never run it): `kernel.perf_event_paranoid` 2 permits user-space counters of one's own processes only (`scope` is `user`: the kernel's share, which on loopback is most of the work of a datagram, is not counted), 1 adds the kernel. On a CPU with two core types the counts of both are added.

- **Unit:** cycles per message; cycles per byte; instructions per message
- **Measured:** external (hardware counters, where the host permits them)
- **Names:** `cycles`, `instructions`, `cache_misses`, `cycles_per_message`, `cycles_per_payload_byte`, `instructions_per_message`, `instructions_per_cycle`, `counter_scope`, `perf_event_paranoid`, `owner_command`
- **Status:** available
- **Cost:** hardware counters on the process while measuring
- **Check:** `efficiency_figures_consistent`, `collected_unavailable_is_not_zero`
