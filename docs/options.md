# Options of the data path

Ways of doing the same work that can be chosen: a configuration key ([config-keys.md](config-keys.md)) where the
choice is made at run time, a build option (`meson_options.txt`) where it is made when the library is built. None of them
changes which messages are delivered, in what bytes, or what an event says about them: they change speed, memory, the
timing of datagrams and, for one, which counters are kept. The defaults are what the library does when nothing is said.

| Option | Kind | Default | Values |
| --- | --- | --- | --- |
| `payload_pool_bytes` | key | `0` | `0` (the heap) or bytes |
| `receive_clock` | key | `datagram` | `datagram`, `call` |
| `confirmation_repeat_delay` | key | `0s` (`peer_heartbeat_delay`) | durations |
| `peer_traffic_counters` | key | `true` | `true`, `false` |
| `send_wait` | key | `gather_by_rate` | `gather_by_rate`, `no_gather`, `gather_after_short_wait`, `gather_after_round`, `fixed_sleep` |
| `send_wait_pause` | key | `200us` | `0us` to `10ms` |
| `send_wait_interval` | key | `10us` | `0us` to `1s` |
| `send_wait_min_datagrams` | key | `2` | 1 to 65536 |
| `send_from_payload` | key | `false` | `true`, `false` |
| `send_segmentation` | key | `true` | `true`, `false` |
| `send_segmentation_max_message` | key | `4194304` | bytes |
| `receive_gather_pause` | key | `0s` | `0s` (no pause) to `10ms` |
| `receive_coalescing` | key | `true` | `true`, `false` |
| `sender_window` | build | `ring` | `map`, `ring` |
| `allocator` | build | `system` | `system`, `jemalloc`, `tcmalloc`, `mimalloc` |

## Payload storage from free lists (`payload_pool_bytes`)

Every message costs a heap allocation where `send()` copies it and another where a received datagram is copied into the
`mdp::buffer` the application gets, each released by another thread than the one that made it. With
`payload_pool_bytes` above 0 these two come from free lists by power-of-two size, 64 bytes to 1 MiB (a larger payload is allocated as before). The
lists belong to the process, not to a context, because a delivered buffer lives as long as the application holds it; a
thread keeps a few blocks of each size and trades them with the shared list in batches. A freed block is kept for the next
payload, at most `payload_pool_bytes` of each size (of the largest value a context of the process was given), and is
not returned to the system: memory stays at what was once in flight, up to that bound. A
payload takes the whole block of its size, so up to twice its bytes. Messages of several datagrams are put together in a
buffer from the heap as before.

## The receiver thread's clock (`receive_clock`)

While the receiver thread handles a datagram it reads the clock to stamp when the peer was last heard, when the
confirmation is due, when a reassembly last made progress and when a sent message ended. With `receive_clock=call` it
reads the clock once when a receive call returns and uses that time for all the call's datagrams (with
`receive_coalescing` these can be thousands). The timeouts are seconds and the heartbeat a hundred milliseconds, far
above the handling of one call; the latency statistics of a confirmation (`latency_histograms`) get that coarse.

## Repeats of confirmations (`confirmation_repeat_delay`)

A confirmation entry is sent when the message is complete and then again, with a doubling wait, until the sender's
watermark shows that it has it. The first repeat comes after twice `peer_heartbeat_delay` (200 ms at the default), which
on a link without loss is mostly a repeat of what already arrived. `confirmation_repeat_delay` sets the base of these
waits alone, leaving heartbeats, hellos, closing notices and block reports at `peer_heartbeat_delay`. A larger value means
fewer confirmation datagrams; when a confirmation is lost, the sender sends the data again after
`packet_retransmission_timeout` and the duplicate is answered at once, so a base above that timeout costs a retransmission
of data for each lost confirmation.

## Counters per peer (`peer_traffic_counters`)

Each datagram is counted twice, for the instance and for its peer. With `peer_traffic_counters=false` it is counted for
the instance only: the counters of datagrams and bytes by class, `messages_sent`, `messages_received`,
`retransmissions_data`, `retransmissions_confirmation`, `blocks_sent`, `blocks_retransmitted`, `blocks_received` and the
`tx_decided_*` of every peer stay 0. The counts of malformed datagrams, of messages delivered and of their outcomes, and
all gauges, are kept per peer as before. This is the one option that changes what the statistics report.

## The sender thread's wait (`send_wait`)

A round of the sender thread that finds nothing to send waits for a notification (`send()`, a received batch, `connect`,
`stop`), at most one millisecond ([architecture/threads.md](architecture/threads.md)). A thread that is woken for every
few datagrams spends more on the wake-ups than on the datagrams; a pause before the wait, during which a notification
costs no system call, lets the work collect and go out in one `sendmmsg` (and, with `send_segmentation`, in longer joined
messages). The pause delays what it gathers by up to `send_wait_pause`. The policies differ in when they pause:

- `gather_by_rate`: the datagrams since the last wait are at least `send_wait_min_datagrams` and went faster than one per
  `send_wait_interval`. A message that is alone in flight is not delayed.
- `no_gather`: never. The least delay, the most calls and wake-ups.
- `gather_after_short_wait`: the last wait ended within `send_wait_interval`. A round trip shorter than the interval is
  taken for a load.
- `gather_after_round`: at least `send_wait_min_datagrams` went since the last wait, however slowly.
- `fixed_sleep`: no waiting for notifications; the thread sleeps `send_wait_pause` and looks again, whether there is
  traffic or not.

## Sending from the message's buffer (`send_from_payload`)

By default the sender thread copies each datagram's payload (a message, or one block of it) into the datagram's slot,
and `sendmmsg` reads it from there. With `send_from_payload=true` the datagram's second `iovec` points into the buffer
`send()` made, so that the one copy in the library on the way out after `send()` is gone. The slot holds a reference to
the buffer until the kernel has taken the datagrams: a confirmation that arrives meanwhile ends the message but not the
bytes. What a packet filter reads, and holds back, are copies as without the key.

## Gathering on the receive side (`receive_gather_pause`)

The receive call returns as soon as one datagram is there, so a receiver thread that is quicker than the arrival makes
many calls of few datagrams, and wakes the sender thread after each. With a pause, when at least 2 datagrams came faster
than one per 10 microseconds since the last look, the thread sleeps that long before its next call and the datagrams
collect in the socket buffer, which must hold them (the pause times the arrival rate). With `receive_coalescing` a call
already takes many datagrams at a high rate, and there is less left to gather.

## The sender window's records (`-Dsender_window=`)

What the sender waits for, a record per message not yet confirmed, is found by its id at every confirmation and by its
deadline at every round. `ring` keeps the records in a ring indexed by the id, which grows with the span from the oldest
pending id to the newest up to `max_enqueued_packets` (rounded up to a power of two) and does not shrink, and links them
into deadline lists by how often a message was sent: no allocation per message, memory by the widest span a peer has had
(about 11 MiB for a peer that once had the whole default span in flight). `map` keeps an ordered map by id and an ordered
set by deadline: two allocations per message, memory by the messages that are pending, for a process with very many peers
or little memory. Every call returns the same in both (`tests/test_sender_window.cc`, both forms are compiled into every
build).

## The allocator (`-Dallocator=`)

`system` is the C library's `malloc`. The others link the named allocator with the library and with what is built against
it here (`pkg-config` names `jemalloc`, `libtcmalloc_minimal`, `mimalloc`); it must be installed when the library is
configured, and none is needed otherwise. It replaces `malloc` for the whole process, the application's own allocations
included, and only if the program links it before the C library, which the dependency and the `pkg-config` file of the
library see to. A sanitizer build keeps `system`. How an allocator keeps memory that one thread allocates and another
frees differs between them; watch the resident size under many senders before choosing one.

## Segmentation and coalescing

`send_segmentation` sends equal datagrams to one peer as one message that the kernel cuts into the same datagrams
(`UDP_SEGMENT`), for messages up to `send_segmentation_max_message`; `receive_coalescing` takes several datagrams of one
sender as one message (`UDP_GRO`) and cuts it again. [config-keys.md](config-keys.md) says what each does and where it stops.
