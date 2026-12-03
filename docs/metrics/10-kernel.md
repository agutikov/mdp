# Kernel

What happens between the library and the network card: socket drops, system call frequency, batch sizes, context switches, socket buffer sizes.

The library sees datagrams only after the kernel handed them over: a datagram the kernel drops because the receive buffer is full is never counted by any instance. Drops are therefore a metric of the host, not of the library.

### `socket_drops`

Datagrams the kernel dropped at the UDP socket: the receive buffer full (`RcvbufErrors`), the send buffer full (`SndbufErrors`), receive errors (`InErrors`), no socket at the port (`NoPorts`), as the change of the host counters over the run. They are datagrams that were sent and not received, so they never exceed the datagrams lost ([reliability](05-reliability.md)). A run in which they are not collected cannot say whether its loss was the network's or the kernel's.

- **Unit:** datagrams
The host counters (`rcvbuf_errors`, `sndbuf_errors`, `in_errors`, `no_ports`: what `nstat` prints as `UdpRcvbufErrors` and so on) are those of the whole network namespace, so other traffic on the host moves them too; the drops of the process's own sockets (`drops`, the last column of `/proc/net/udp`) belong to it alone and are kept after the socket closes as the last value seen. The checks hold the second against the first and against the datagrams the library lost.

- **Measured:** external (`/proc/net/snmp`, `/proc/net/udp`)
- **Names:** `drops`, `rcvbuf_errors`, `sndbuf_errors`, `in_errors`, `no_ports`, `in_csum_errors`, `mem_errors`, `in_datagrams`, `out_datagrams`, `socket_receive_buffer`
- **Status:** available
- **Cost:** two reads of `/proc` per run, one per sample for the sockets
- **Check:** `socket_drops_consistent`, `collected_unavailable_is_not_zero`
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
- **Measured:** external (`/proc/<pid>/task/*/status`, summed over the threads seen)
- **Names:** `voluntary_ctxt_switches`, `involuntary_ctxt_switches`, `minor_faults`, `major_faults`
- **Status:** available
- **Cost:** one read of `/proc` per thread per sample
- **Check:** `context_switches_consistent`

### `ip_fragmentation`

Fragments the kernel made or reassembled over the run (`frag_oks`, `frag_fails`, `frag_creates`, `reasm_reqds`, `reasm_oks`, `reasm_fails`, `reasm_timeout`): the change of the host's IP counters. The library never fragments a datagram (it refuses one above the MTU), so a change here is the host's other traffic or a path with a smaller MTU than the run was set up for.

- **Unit:** datagrams; fragments
- **Measured:** external (`/proc/net/snmp`)
- **Names:** `frag_oks`, `frag_fails`, `frag_creates`, `reasm_reqds`, `reasm_oks`, `reasm_fails`, `reasm_timeout`
- **Status:** available
- **Cost:** two reads of `/proc` per run
- **Check:** `kernel_shares_consistent`

### `softirq_share`

Share of the host's softirqs that were network receive work over the run: $\text{NET\_RX} / \sum \text{softirqs}$, from the change of `/proc/softirqs` (`net_rx`, `net_tx`, `total`, `net_rx_share`). It counts the whole host. On loopback the receive work of a datagram runs in the softirq of the sending thread's CPU.

- **Unit:** ratio (0 to 1)
- **Measured:** external (`/proc/softirqs`)
- **Names:** `net_rx`, `net_tx`, `total`, `net_rx_share`, `net_tx_share`
- **Status:** available
- **Cost:** two reads of `/proc` per run
- **Check:** `kernel_shares_consistent`

### `socket_queues`

Highest receive and send queue of the process's UDP sockets in bytes: `rx_queue_peak` and `tx_queue_peak` from `/proc/net/udp` at every sample, `recv_q_peak` and `send_q_peak` from `ss -uamn` at every fourth sample. A receive queue that reaches the buffer (`socket_receive_buffer`) is a socket about to drop. A peak of a sample is the highest value sampled, not the highest value.

- **Unit:** bytes
- **Measured:** external (`/proc/net/udp`, `ss`)
- **Names:** `rx_queue_peak`, `tx_queue_peak`, `recv_q_peak`, `send_q_peak`, `socket_receive_buffer`
- **Status:** available
- **Cost:** one read of `/proc` per sample, one `ss` run per four samples; without `ss` that figure is unavailable
- **Check:** `kernel_shares_consistent`
