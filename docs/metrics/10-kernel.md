# Kernel

What happens between the library and the network card: socket drops, system call frequency, batch sizes, context switches, socket buffer sizes.

The library sees datagrams only after the kernel handed them over: a datagram the kernel drops because the receive buffer is full is never counted by any instance. Drops are therefore a metric of the host, not of the library.

### `socket_drops`

Datagrams the kernel dropped at the UDP socket: the receive buffer full (`RcvbufErrors`), the send buffer full (`SndbufErrors`), receive errors (`InErrors`), no socket at the port (`NoPorts`), as the change of the host counters over the run. They are datagrams that were sent and not received, so they never exceed the datagrams lost ([reliability](05-reliability.md)). A run in which they are not collected cannot say whether its loss was the network's or the kernel's.

- **Unit:** datagrams
- **Measured:** external (`/proc/net/snmp`, `nstat`)
- **Names:** none
- **Status:** not available
- **Missing:** a collector of the host's UDP counters; the library only reports the socket buffer size it got (`socket_receive_buffer`) and warns when the kernel capped it
- **Cost:** two reads of `/proc` per run
- **Check:** `predicate_socket_drops_explain_loss`, `predicate_unavailable_is_not_zero`
- **Headline:** yes

### `syscall_rate`

Socket calls per second: `recvmmsg_calls` and `sendmmsg_calls` over the interval, each call returning or sending at least one datagram. Every datagram sent goes through a counted `sendmmsg` call: `sendmmsg_datagrams` equals `tx_packets`.

- **Unit:** calls per second
- **Measured:** library (instance counters, from the time series)
- **Names:** `recvmmsg_calls`, `sendmmsg_calls`, `recvmmsg_datagrams`, `sendmmsg_datagrams`
- **Status:** available
- **Cost:** none beyond the counters the library keeps
- **Check:** `batch_counters_consistent`

### `batch_size`

Mean datagrams per call: $\text{recvmmsg\_datagrams} / \text{recvmmsg\_calls}$ and $\text{sendmmsg\_datagrams} / \text{sendmmsg\_calls}$. At least 1 whenever a call was made; the mean fill of a call is the cost of a system call spread over its datagrams.

- **Unit:** datagrams per call
- **Measured:** library (instance counters)
- **Names:** `recvmmsg_datagrams`, `recvmmsg_calls`, `sendmmsg_datagrams`, `sendmmsg_calls`
- **Status:** available
- **Cost:** none beyond the counters the library keeps
- **Check:** `batch_counters_consistent`

### `socket_buffer_size`

The sizes the kernel accepted for the send and receive buffers, read back after setting them (Linux caps the request at `net.core.rmem_max` and `net.core.wmem_max` and shows the size doubled).

- **Unit:** bytes
- **Measured:** library (instance, fixed after construction)
- **Names:** `socket_receive_buffer`, `socket_send_buffer`
- **Status:** available
- **Cost:** two `getsockopt` calls at construction
- **Check:** `batch_counters_consistent`

### `context_switches`

Voluntary and involuntary context switches of the process and of each thread over the run.

- **Unit:** switches
- **Measured:** external (`/proc/<pid>/task/*/status`)
- **Names:** none
- **Status:** not available
- **Missing:** a collector of context switches
- **Cost:** one read of `/proc` per thread per sample
- **Check:** `predicate_unavailable_is_not_zero`
