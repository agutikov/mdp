# Options of the data path

Ways of doing the same work that can be chosen: a configuration key ([config-keys.md](config-keys.md)) where the
choice is made at run time, a build option (`meson_options.txt`) where it is made when the library is built. None of them
changes which messages are delivered, in what bytes, or what an event says about them: they change speed, memory, the
timing of datagrams and, for one, which counters are kept. The defaults are what the library does when nothing is said.

| Option | Kind | Default | Values |
| --- | --- | --- | --- |
| `receive_clock` | key | `call` | `datagram`, `call` |
| `confirmation_repeat_delay` | key | `0s` (`peer_heartbeat_delay`) | durations |
| `peer_traffic_counters` | key | `true` | `true`, `false` |
| `engine_idle` | key | `spin_then_sleep` | `spin_then_sleep`, `sleep`, `spin` |
| `engine_spin` | key | `50us` | `0us` to `10ms` |
| `send_wait` | key | `gather_by_rate` | `gather_by_rate`, `no_gather`, `gather_after_short_wait`, `gather_after_round`, `fixed_sleep` |
| `send_wait_pause` | key | `200us` | `0us` to `10ms` |
| `send_wait_interval` | key | `10us` | `0us` to `1s` |
| `send_wait_min_datagrams` | key | `2` | 1 to 65536 |
| `send_segmentation` | key | `true` | `true`, `false` |
| `send_segmentation_max_message` | key | `4194304` | bytes |
| `receive_gather_pause` | key | `20us` | `0s` (no pause) to `10ms` |
| `receive_coalescing` | key | `true` | `true`, `false` |
| `sender_window` | build | `ring` | `map`, `ring` |

## The engine's clock (`receive_clock`)

While the engine handles a datagram it reads the clock to stamp when the peer was last heard, when the
confirmation is due, when a reassembly last made progress, when a sent message ended and when a received one entered the
delivery queue. With `receive_clock=call`, the default, it reads the clock once when a receive call returns and uses that
time for all the call's datagrams (with `receive_coalescing` these can be thousands); with `datagram` it reads it as each
one is handled. The timeouts are seconds and the heartbeat a hundred milliseconds, far above the handling of one call;
the latency statistics (`latency_histograms`) and the message trace get as coarse as that.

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

## Gathering data to send (`send_wait`)

The engine sends what is queued as soon as it has handled what arrived ([architecture/threads.md](architecture/threads.md)).
An engine that sends every few messages as they appear spends more on its calls than on the datagrams; after it has sent
what there was it can hold further data back for `send_wait_pause`, so that what is queued meanwhile goes out in one
`sendmmsg` (and, with `send_segmentation`, in longer joined messages). The pause delays what it gathers by up to
`send_wait_pause`. A peer for which a whole round of datagrams waits is not held back, and neither are confirmations,
heartbeats, nor receiving. The policies differ in when they hold back:

- `gather_by_rate`: the datagrams since the engine last asked are at least `send_wait_min_datagrams` and went faster than
  one per `send_wait_interval`. A message that is alone in flight is not delayed.
- `no_gather`: never. The least delay, the most calls.
- `gather_after_short_wait`: the engine last had nothing to do for less than `send_wait_interval`. A round trip shorter
  than the interval is taken for a load.
- `gather_after_round`: at least `send_wait_min_datagrams` went, however slowly.
- `fixed_sleep`: never held back; with nothing to do the engine sleeps `send_wait_pause` and looks again, whether work
  was queued or not (a datagram that arrives ends the sleep). `engine_idle` has no say then.

## Waiting with nothing to do (`engine_idle`, `engine_spin`)

The engine, and a call of `receive()` or `poll_events()` that waits, either go on looking for work (a spin, which costs
processor time while it lasts; at each turn it gives its processor to any thread that waits for one) or sleep until woken (which costs a system call on each side and the time the processor takes to
run the thread again). `spin_then_sleep`, the default, spins for `engine_spin` after the last work and then sleeps: a
stream or a request/response exchange whose gaps are shorter than the spin takes no wake-ups. `sleep` sleeps at once.
`spin` never sleeps: one processor per context busy with or without traffic, and one per waiting call.

## Gathering on the receive side (`receive_gather_pause`)

The receive call takes what is there, so an engine that is quicker than the arrival makes many calls of few datagrams,
and each call is followed by a round of sends that confirms them. With `receive_coalescing` a call takes at least what one
send of the peer brought, and an engine that keeps up takes no more than that: at 1 KiB over the loopback it is one send of
the peer a call, in place of eight or more of an engine that runs a little behind, and both ends pay for the calls and the
confirmations. With the pause, when at least 32 data datagrams of 2048 bytes or less in the mean (1K blocks, or messages as short) came faster
than one per 10 microseconds since the last look, the engine makes no further receive call for that long (it goes on
sending) and the datagrams collect in the socket buffer, which must hold them (the pause times the arrival rate). Longer
datagrams are not waited for: the bytes of 4K and 8K blocks cost more than their calls, and a pause there lowers the rate.
Fewer than 32 start none either: with little in flight (a few messages, one request) the next datagrams come only after what
was taken has been answered, and a pause would only delay them. Confirmations alone start no pause, so a side that only
sends is not held up. `0s` turns it off.

## The sender window's records (`-Dsender_window=`)

What the sender waits for, a record per message not yet confirmed, is found by its id at every confirmation and by its
deadline at every round. `ring` keeps the records in a ring indexed by the id, which grows with the span from the oldest
pending id to the newest up to `max_enqueued_packets` (rounded up to a power of two) and does not shrink, and links them
into deadline lists by how often a message was sent: no allocation per message, memory by the widest span a peer has had
(about 11 MiB for a peer that once had the whole default span in flight). `map` keeps an ordered map by id and an ordered
set by deadline: two allocations per message, memory by the messages that are pending, for a process with very many peers
or little memory. Every call returns the same in both (`tests/test_sender_window.cc`, both forms are compiled into every
build).

## Segmentation and coalescing

`send_segmentation` sends equal datagrams to one peer as one message that the kernel cuts into the same datagrams
(`UDP_SEGMENT`), for messages up to `send_segmentation_max_message`; `receive_coalescing` takes several datagrams of one
sender as one message (`UDP_GRO`) and cuts it again. [config-keys.md](config-keys.md) says what each does and where it stops.
