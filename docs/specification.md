# Specification

What the library is for, what was decided and why, what the tests hold, and what it does not do. How it behaves in
detail is in [protocol.md](protocol.md) (wire and rules), [api.md](api.md) (the calls), [memory.md](memory.md) and
[options.md](options.md); measured figures are in [performance.md](performance.md).

## Goals

MDP carries messages, not byte streams, over UDP between the components of distributed systems. In priority order:

1. **Many small, independent messages, reliably, at the highest rate.** The reference case is random 4 KiB network disk
   I/O: requests and answers, many in flight at once.
2. **Loss slows communication, never stops it.** Only what is lost is sent again; what has arrived is delivered without
   waiting for the rest.
3. **Acceptable bytes per second.** TCP can do better in ideal conditions.
4. **Message sizes applications need:** 4 MiB on home and office networks (MTU 1500), 64 to 256 MiB on server networks
   (MTU 9000).
5. **Whole messages:** the application sends and receives them ready to use.
6. **Clusters:** software-defined storage, databases, distributed data-intensive applications.

The rate may be bought with CPU, memory and latency. It is never bought with which messages are delivered, their bytes,
delivery at most once, or the report of an outcome. Memory that grows without bound is a defect.

## What is promised

- A message reaches the peer's application at most once, and exactly once when the sender is told `delivered` and the
  receiving application goes on taking messages.
- `delivered` means that the peer's library holds the message for its application, so the sender may free it. It does
  not say that the application took or processed it: that is the application's protocol. A receiver that ends without
  taking its queue loses what it confirmed.
- Every other outcome is named. `refused_by_peer`: not delivered. `timeout`, `peer_restarted`,
  `datagram_exceeds_mtu`: unknown.
- Messages are independent and unordered.
- Configuration changes speed and resources, never the content of a delivered message. The memory keys also decide what
  is refused (`queue_full`, `message_too_large`, an address above `max_peers`).

## Decisions in force

| Decision | Reason |
| --- | --- |
| Ordinary UDP sockets on Linux with `recvmmsg`/`sendmmsg`, `UDP_SEGMENT` and `UDP_GRO` | runs without privileges or special devices; batching keeps the system calls per datagram low |
| One thread per context (the engine) and one socket; more CPUs are used by more contexts | the protocol state has one owner and no hand-over inside the library; splitting the work of one context over more threads did not raise the rate |
| One confirmation ends a message, sent when the library holds it | the sender frees its buffer as early as it safely can; anything later is the application's protocol |
| A confirmation carries the incarnation of the run that sends it and of the run it answers; there is no handshake packet | a restarted peer is recognised at once, and a repeated confirmation of an old run cannot end a new message |
| Datagrams are `20 + block_size` bytes at most; the bitmap of a whole message is one confirmation entry | a receiver posts identical buffers; the largest message follows from the block size ([protocol.md](protocol.md), "Size model") |
| IP never fragments a datagram; one above the MTU is an error for that peer; the block size is not negotiated or adapted | one lost fragment loses the datagram, and reassembly of fragments can join the wrong ones |
| The checksum is CRC-32C of header and payload in the header, off by default | UDP has a checksum of its own; nothing follows the payload, so it is the application's bytes only |
| All memory of the data path is taken when the context is made | a new peer or a burst in the middle of an overload must not depend on an allocation; there is no on-demand mode |
| A receiver whose application is behind holds its confirmations | its senders stop at their limit in flight instead of filling a queue that then drops |
| Single calls (`send`, `receive`) and batch calls (`claim`, `commit`, `take`) both exist, neither is the default | the first hand the application buffers of its own, the second move messages in the library's memory |
| The application's own header is part of the payload | the library reads no application vocabulary |
| Logging through spdlog (part of the public headers), JSON through Glaze (not in them); release is the default build | no logger of its own to maintain; the application can give its own sinks |

No compatibility between versions is kept yet, on the wire or in the interface: both ends run the same one.

## What the tests hold

The reference for delivery is `tests/oracle/oracle.h`, an ideal reliable channel made of sets and hashes with no
protocol knowledge: all that is received was sent with the same bytes, nothing twice, and after quiescence everything
sent and not reported as timed out has arrived.

| Held | Tests (`meson test` names) |
| --- | --- |
| The oracle's verdict under loss, duplication and reordering, one datagram and many | `lossy`, `reliable`, `large`, `large_invariance`, `blocklists`, `batch`, `size_model` |
| The same answer at every option and at the ends of the sizing keys | `options`, `sizes`, `segmentation` |
| Window invariants: the watermark never decreases nor passes an unconfirmed id, in flight within the limit, no state left after quiescence | `properties`, `windows`, `sender_window`, `receiver_window` |
| A restarted peer is a new run | `restart` |
| Every accepted message gets an outcome across stop; nothing confirmed is lost by `stop(timeout)` | `send_seal`, `stop_sequence` |
| Nothing is allocated by the library after the start; reassembly stays within its limits | `data_path`, `timing_alloc`, `reassembly`, `memory_plan` |
| The copies of payload the library makes are the counted ones | `copies`, `check_payload_copies` |
| A malformed datagram is counted, dropped, never read past, never confirmed | `malformed`, `wire` |
| No fragmentation; fatal system-call errors are reported to the owner and never end the process | `mtu`, `errors`, `overflow` |

## Defaults and what they trade

All keys and defaults: [config-keys.md](config-keys.md). The ones to know:

| Default | Gives | Costs |
| --- | --- | --- |
| `memory_limit=1G`, `max_peers=64` | no allocation later | the process is above 1 GiB resident from the start, per context; what does not fit is refused. The largest message and the reassembly memory are each at most a sixteenth of the limit |
| `block_size=1K` | fits an MTU of 1500 | more datagrams per message; a 4 KiB message with a header needs 8 KiB blocks to be one datagram (MTU 9000) |
| `checksum=off` | no CPU for it | corruption that the UDP checksum misses is delivered |
| `max_datagrams_in_flight=2048` | bounds the burst into the peer's socket buffer | on a long path the rate is one limit per round trip |
| `packet_retransmission_timeout=200ms`, `retransmission_retry_limit=10`, doubling to 64 times | survives long outages | a message to a silent peer ends as `timeout` only after 76.6 s |
| `confirmation_hold_percent=50` | a slow receiver slows its senders instead of dropping | `delivered` comes later; two applications that each wait for all outcomes before receiving can time each other out ([api.md](api.md)) |
| `engine_idle=spin_then_sleep`, `engine_spin=50us` | no wake-ups within a busy exchange | CPU while spinning; an idle context wakes every millisecond |
| `send_wait=gather_by_rate`, `receive_gather_pause=20us` | fewer system calls and confirmations under load | a bounded added delay under load ([options.md](options.md)); both defaults were chosen over loopback |
| `socket_receive_buffer=16M`, `socket_send_buffer=16M` | room for bursts | the kernel caps them at `net.core.rmem_max` / `wmem_max` (warned at start); a full buffer drops datagrams |

## Not part of the library

Congestion control and a receiver-advertised window; authentication, admission and encryption; IPv6; ordering and
pairing of requests with answers; path MTU discovery or adaptation of the block size; a version or magic field on the
wire; empty messages; message ids beyond $2^{53}$ per peer; kernel bypass and other I/O backends.

## Known limitations

- Linux and IPv4 only. Nothing has been verified over a real network link.
- No congestion control: the limit in flight is a fixed number per peer, which a slow link or many senders to one socket
  can exceed. The kernel then drops, and the senders' shares are unequal.
- The retransmission timeout is fixed, not derived from the round trip. A datagram lost twice, or with nothing after it,
  waits for the timer, and after an outage traffic resumes at the next resend.
- One message that stays unconfirmed stops new ones once the ids after it fill the window
  (`stats.memory.span`, 8192 at the defaults).
- Reassembly memory is shared by all peers without a share of each. A bound only a few messages deep lowers the rate
  sharply: blocks are refused and sent again.
- A round of sends serves peers in the order of their ids: with too few `send_slots`, the later ones wait.
- Any well-formed datagram from a new address takes one of the `max_peers` places until it is evicted.
- Under very high loss messages end as `timeout`. So can messages when both ends stop at once, or when one is lost in
  flight as the receiver closes.
- Data datagrams carry no incarnation: one of a peer's old run that arrives late is taken as the new run's. A restarted
  peer whose clock stepped back is not recognised until its old state is evicted.
- Small requests beside a very large transfer to the same peer have a high tail latency.

## Known defects

- `retransmission-counted-before-sent`: a retransmission of a message of one datagram counts against
  `retransmission_retry_limit` when it falls due, not when it is sent. When more are due than a round has room for, a
  message can be given up (`timeout`) after fewer transmissions than the limit says, or none. Blocks of larger messages
  are not affected.
- `stop-sequence-tsan-flaky`: `stop(timeout)` asks twice whether the network part is complete. A datagram that arrives
  between the two makes it return false although the sequence ran to its end; the test `stop_sequence` can fail for it,
  mostly under a sanitizer.
- `stop-sequence-flaky`: `stop_sequence` has also failed under AddressSanitizer with `stop()` returning false; whether
  the cause is the one above is not established.
- `sender-loop`: a `sendmmsg()` that fails with `EAGAIN`, `EINTR` or `ECONNREFUSED` is retried at once, without back-off
  or limit; while that repeats, the context receives and sends nothing. Found by reading the code, never reproduced.
