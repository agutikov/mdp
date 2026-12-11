# Library API

Headers: `include/mdp/context.h`
(entry point), `include/mdp/batch.h` (the batch calls), `include/mdp/config.h`,
`include/mdp/messages.h`, `include/mdp/stats.h`. Configuration
keys: [config-keys.md](config-keys.md). Statistics: [statistics.md](statistics.md).

A context (`mdp::context`) is one instance of the protocol: it owns a UDP socket, one thread (the engine), the peer
table, the counters and its configuration. A process may hold any number of contexts, each with its own local port; no
state is shared between them, and the library has no mutable global state.

**IPv4 only.** Addresses and peers are IPv4 UDP endpoints; a context refuses an
IPv6 listen address.

## Lifecycle

- `context ctx(cfg)` binds the socket. It throws `std::invalid_argument` for a configuration it cannot honour,
  `std::system_error` when the socket cannot be set up, and `mtu_error` when the interface it is bound to cannot carry
  the largest datagram ("Datagram size and the MTU").
- `start()` starts the engine thread. It throws `std::logic_error` when the context was started or stopped before, and
  `std::system_error` when the thread cannot be created or pinned; a `start()` that fails after the thread was running
  leaves the context stopped.
- `stop()` stops the engine and returns when its thread has exited; it is idempotent, and a stopped context cannot be
  started again. With a timeout it first runs the stop sequence ("Stopping").
- The destructor calls `stop()`.

## Errors

Errors of setting up (bind, resolve, thread creation) are exceptions of the constructor, `start()` and `resolve()`. An
error that happens later in the engine thread (an unrecoverable errno of `recvmmsg()` or `sendmmsg()`, or more than
`max_pending_confirmations` confirmed ids of one peer that its watermark has not passed) never ends the process: the
context records the first such error, stops its engine, calls `config::on_error` (if set) from the engine thread, and
reports it through `failed()` and `last_error()`. `stop()` and the destructor still work, and join, after a failure.

## Behaviour of the data path

A message may be up to `max_message_size` bytes: by default the most the block
size carries, `8 * (block_size - 24) * block_size` (7.8 MiB with the default 1 KiB
blocks, 127.2 MiB with 4 KiB, 510.5 MiB with 8 KiB; a lower value can be
configured), and it is at most about a sixteenth of `memory_limit` (just under 64 MiB
at the default of 1 GiB; [memory.md](memory.md)). One that does not fit a block (`block_size`: 1 KiB, 4 KiB or 8 KiB;
a datagram is the 20-byte header plus at most one block, so the MTU must be at
least `block_size + 48`: 1500 for 1 KiB, 9000 for 4 KiB and 8 KiB; see "Datagram
size and the MTU") is sent as
blocks, confirmed and retransmitted block by block and reassembled by the
receiver; the application sees whole messages only, delivered once. The receiver
holds incomplete messages within `max_incomplete_messages`,
`max_reassembly_bytes` and `reassembly_timeout`; blocks beyond the limits are
dropped unconfirmed and sent again later. `block_size` must be the same on both
ends, and `max_message_size` should be. The
sender keeps every message until the peer confirms it and sends it again when
no confirmation arrives within `packet_retransmission_timeout`; each further
wait doubles, `max_backoff_doublings` (6) times at most, so up to 64 times the
timeout. After `retransmission_retry_limit`
retransmissions the message is given up: event `timeout`, state `timed_out`.
That outcome is *unknown*: the peer may have received the message and only its
confirmations were lost.

The receiver drops duplicates (it confirms them again), drops messages the
sender has given up once it learns that, and queues the rest for `receive()` or
[`take()`](#the-batch-calls)
(at most `max_rx_queue`; when the queue is full the packet is dropped
unconfirmed and the sender retransmits; confirmations are held back before that,
below). A message is confirmed once: when the
receiving library holds it in its queue for the application, the sender ends the
message with the event and state `delivered`. That is the whole meaning of
`delivered`: the message is in the peer's application memory, so the sender may
release its buffer. The peer's application may not have called `receive()` or `take()` yet,
and what it does with the message is its own protocol (a response, an
acknowledgement of its own, nothing). A message given
up and arriving anyway after the receiver learned of it is dropped and counted
(`stale_dropped`). The peer's application gets each message at most once, and exactly once when the sender is told
`delivered` and the application goes on receiving.

What paces a stream ([protocol.md](protocol.md), "Pacing and repair"; 0 in a key
turns its rule off):

- At most `max_datagrams_in_flight` (2048) datagrams to one peer are sent and not
  confirmed. What is more waits in the queue (state `queued`) and, when the peer has
  confirmed nothing for the time the retransmissions of a message take, ends as
  `timeout` without having been sent.
- A datagram is sent again before its timer when one
  `early_retransmission_distance` (64) later is confirmed
  (`tx_decided_early_retransmission_packets`).
- While more than `confirmation_hold_percent` (50) of `max_rx_queue` waits for
  `receive()` or `take()`, or is held as views not released, nothing received is
  confirmed: the senders stop at their limit, and
  `receive()` releases the confirmations. Nothing is lost by it, but a sender sees
  `delivered` later, and an application that does not call `receive()` for the
  retransmissions' time (76.6 s at the defaults) makes its senders report `timeout`
  for messages it will still get. Two applications that each wait for all their
  outcomes before they receive anything wait for each other once both queues are
  above the mark, at the defaults with more than 8192 messages each way: what is
  not confirmed by then ends as `timeout`, and no more reaches each application
  than its queue holds (`max_rx_queue`, 16 384). Call `receive()` while waiting
  for outcomes.

`send()` returns `queue_full` when `max_enqueued_messages` messages to the peer
are queued or not yet confirmed; messages also wait in the queue while no place in
flight is free, and while the span between the last message sent and the peer's
watermark has reached `max_enqueued_packets`.

Limits: message ids to one peer run to 2^53; beyond that `send()` returns
`id_space_exhausted` and the instance stops with that error.

## Stopping

`stop()` ends the engine at once: messages not yet confirmed stay unconfirmed
and what is in the delivery queue stays there. `stop(timeout)` runs a sequence that
keeps the promise of a confirmation: a message the library confirmed is in the
application's hands, so it reaches `receive()` unless the application does not take
it in time. `stop(network_timeout, application_timeout)` gives each part its own
budget; `stop(timeout)` gives both the same one, so the whole is at most twice that.
The call blocks, so `receive()` (or `take()`) has to be called from another thread meanwhile.

1. **Closing.** `send()`, `claim()` and `commit()` return `stopped`. New peers are refused (no record, no
   reply; counted `peers_refused_closing`) and so are new message ids from known
   peers (not stored, not confirmed; counted `messages_refused_closing`). Messages
   already seen are finished: blocks of an incomplete message are taken, a duplicate
   of a confirmed message is answered again. The messages this context sent run on
   to their confirmation or timeout. A **closing notice** tells every peer that
   new ids are refused and names the ids that were; the peer ends those messages
   (and the ones it still has queued for this context) with the event and state
   `refused_by_peer`: the message was not delivered, and the application can send it
   elsewhere. A message sent to an address that had no record ends as a `timeout` at
   its sender (outcome unknown), as one sent to a closed socket does.
2. **Network closed.** When nothing seen is incomplete, nothing owed is pending,
   every peer's watermark has passed every id this context confirmed or refused to
   it (so the peer has the confirmations) and a closing notice to every peer has
   been sent, or when the network budget has passed, the engine stops and the
   socket is closed: the kernel drops what arrives later. A confirmation lost on the
   way is thus sent again before the socket closes. A closing notice is not
   confirmed: the peer of a lost one learns nothing from it and gets timeouts.
3. **The application takes what is queued.** The call waits until `receive()` or
   `take()` has handed out every queued message, up to the application budget; the
   rest is dropped, counted in `messages_dropped_at_stop` (instance and peer) and
   logged with the number. It does not wait for views to be released: they stay
   valid.

It returns true when nothing was left: no own message pending, nothing owed,
nothing incomplete, every peer saw the last confirmations and was sent a closing
notice, and nothing was dropped.
A network budget of 0 closes the socket at once and only drains the application;
`stop()` with no budget is the immediate stop. `poll_events()`, `message_state()` and
`stats_snapshot()` work after the stop, and so does `local_endpoint()`.

```cpp
std::thread app([&] {                       // the application keeps taking messages
    std::vector<mdp::received_message> in;
    while (!done) { ctx.receive(in, 64, 100ms); handle(in); in.clear(); }
});
bool clean = ctx.stop(5s, 2s);              // up to 5 s for the network, 2 s for the application
done = true;
app.join();
auto s = ctx.stats_snapshot();              // s.counters.messages_dropped_at_stop: confirmed, never received
```

## Datagram size and the MTU

IP never fragments a datagram of the library: one lost fragment loses the whole
datagram, and a 16-bit IP id that wraps at a high packet rate lets IPv4 reassembly
join fragments of different datagrams, which the 16-bit UDP checksum can miss
while the library's own checksum is off by default. A datagram larger than the
MTU is therefore an error, never a warning. The largest datagram of an instance is
`28 + 20 + block_size` bytes on the wire (IPv4 and UDP headers, the datagram
header, one block): 1072, 4144 and 8240 bytes for the three block sizes
(`max_datagram_on_wire(block)`, `datagram_fits_mtu(mtu, block)` in `config.h`;
the statistics carry the first as `socket.max_datagram_on_wire`).

- The socket is created with `IP_MTU_DISCOVER` set to `IP_PMTUDISC_DO`: the kernel
  never fragments, and a datagram above the path MTU it knows fails with `EMSGSIZE`.
- **The interface.** When the context is bound to one address, the MTU of its
  interface is read at construction (`socket.interface_mtu`); if the largest
  datagram does not fit, the constructor throws `mtu_error` (`what()` names the MTU
  and the datagram size) and no context exists. Bound to `0.0.0.0` there is no
  one interface to ask and nothing is checked at construction.
- **A peer.** `connect()` reads the MTU of the route to the address (a connected UDP
  socket and `IP_MTU`) every time it is called; when the largest datagram does not
  fit, it throws `mtu_error` and nothing is sent to that address (`peers_refused_mtu`
  counts it); if there is a record of the peer already, every message to it that was
  queued or sent and not confirmed ends with `datagram_exceeds_mtu`. A peer that
  appears by a datagram gets the same check at its first datagram, before `send()`
  can find it: if the route is too small the peer is refused for data, an error is
  logged and counted, `send()` to it returns `datagram_exceeds_mtu`,
  `peer_info::mtu_refused` and the peer gauge `mtu_refused` are set, and
  nothing is queued for it. Other peers are not affected. The MTU found is the peer
  gauge `path_mtu` (0: the system gave none, and the datagram is sent: the kernel
  still never fragments). Calling `connect()` again looks the route up again and
  takes the refusal back when the datagram fits.
- **A path that shrinks.** When the kernel refuses a datagram with `EMSGSIZE` while
  sending (an ICMP "fragmentation needed" lowered the path MTU after the check),
  that datagram is dropped and counted (`datagrams_refused_mtu`), and that peer is
  refused for data: every message to it that was queued or sent and not confirmed
  ends with event and state `datagram_exceeds_mtu` (the outcome is unknown: the peer may
  have had it; `messages_datagram_exceeds_mtu`), nothing is retried as it was and
  nothing is fragmented. The context and the other peers go on; the error is not
  reported through `last_error()`.
- `config::mtu_source` replaces the system's answers for tests and simulations;
  empty (the default), the system is asked.

## Peers

A peer is a remote address. `connect()` creates it if needed and pins it;
a datagram from an unknown address creates an unpinned peer while fewer than `max_peers` exist. A peer that is not
pinned, not blacklisted and has nothing held for it or from it (no message queued or unconfirmed, no confirmation still
owed or waiting to be passed by a watermark, no batch sender open and no view held) is evicted after
`peer_heartbeat_timeout` of silence (`config::on_peer_evicted`). A peer id is valid until the peer is evicted; a datagram
from an evicted peer creates it again with a new id. `peers(active)`
lists peers a datagram arrived from within `peer_heartbeat_timeout`;
`peers(connected)` the pinned ones; `peers(all)` every record, blacklisted ones
included. `blacklist(address)` makes the context drop the datagrams of that
address without any reply and makes `send()` to it fail with `peer_blacklisted`.
`connect()` and `blacklist()` throw `std::invalid_argument` for an address that
is not IPv4.

**A peer that starts again.** Every run of an instance has an incarnation
(`context::incarnation()`: start time in milliseconds and process id, never 0,
greater for a later start), announced in every confirmation, heartbeats included,
together with the incarnation of the peer's run it answers. A peer record starts
without data traffic: the instance announces its own incarnation, and messages
wait (state `queued`) until the peer has answered it, which closes the window in
which data of a new run could meet the old run's state. A message that waits as
long as a sent one would need to run out of retransmissions ends as `timeout`.
When a confirmation from an address carries a greater incarnation than the one
known, the peer is a new run: what was received from the old run is forgotten,
messages to it that were not yet confirmed end with event and state
`peer_restarted` (the outcome is unknown: it may have had them),
`peers_restarted` counts it, `config::on_peer_restarted` is called, and the record
(peer id, pin, counters) and the ids to the peer continue: its next ids are those
after the last one sent. Entries and watermark of a confirmation count only when
it answers the instance's current run; one that answers another run, or none, is
ignored (`stale_incarnation` when it names another), and one from an older run
of the peer is dropped whole. `reset_peer(address)` does the same on purpose: it
announces a new, greater incarnation to that peer, which then restarts its side.
Limits: a datagram of the old run that is still on its way when the new run is
recognised carries no incarnation (data datagrams have none) and is taken as the
new run's; a restarted peer whose clock stepped back looks older and is not
recognised until the old state is evicted (warned, `stale_incarnation`).

## Sending and receiving

`send(peer, payload)` takes `std::span<const std::byte>`, copies the payload and returns `{peer, id, status}`; the
engine transmits it later. Ids to one peer are 1, 2, 3, ... in the order
of the calls (calls from several threads are serialised per peer). A message to
several peers (`send(span<peer_id>, payload)`, `send_batch`) gets an independent id
and independent events per peer; the message is copied once for each of them (a message of one datagram into a
slot, a larger one into blocks, `send()` taking the blocks of each peer: a message of 1 MiB to 8 peers holds 8 MiB of
the send pool). `status` is `queue_full` when the peer's limits or the memory of the context are reached (try
again later), `message_too_large` when the message could never be admitted: above `max_message_size`, or needing more
blocks than one peer can ever hold (`stats.memory.max_send_message_size` is the largest; `max_message_size` is what a receiver accepts).

A received message's `payload` is an `mdp::buffer` (`include/mdp/buffer.h`): owning, move-only,
`size()`, `data()`, `cspan()`/`span()` views; raw bytes are never `std::vector`. It is the
application's to keep: it holds no memory of the context. `receive()` makes it on the caller's thread, by copying the
message out of the library's memory (out of its blocks, for a larger message), which is what lets the buffer outlive the
context; the copy is counted (`copies.out_bytes`).

`receive(out, max, timeout)` and `poll_events(out, max, timeout)` append to a
vector; with timeout 0 they only look, otherwise they wait for the first item. Received messages come from all peers
in arrival order, which is not the order of their ids, each once.
Both queues are bounded (`max_rx_queue` for received messages, `max_pending_events`);
a full delivery queue makes the library drop data packets unconfirmed (the sender
retransmits; confirmations are held back long before, `confirmation_hold_percent`), a full
event queue discards the oldest events, each with one warning
in the log. Nothing is delivered by callback.

The memory of the data path is taken when the context is made and written then (`memory_limit`, `max_peers`:
[memory.md](memory.md)): a new peer, a burst, loss and a larger message allocate nothing. What does not fit is
refused: `send()`, `claim()` and `claim_message()` return `queue_full` when the peer's slots or the blocks of larger messages have no room, a
datagram from an address when `max_peers` peers exist is dropped and counted, and `connect()` then throws
`peer_limit_error`. What the application holds (its own payloads, the buffers `receive()` returns) is not part of it.

`message_trace(out)` appends the records of the message trace (`message_trace_capacity` records of the
last messages with their `steady_clock` stamps, oldest first; nothing when it is off), and `stats_snapshot()`
carries the latency histograms (`latency_histograms`); both are described in [statistics.md](statistics.md#timing).
`mdp/histogram.h` is the histogram the library uses, for an application that wants to bin its own latencies the
same way.

`message_state(peer, id)` reports where a message is; the last
`max_tracked_messages` ids per peer are tracked, older ones read `unknown`.

## The batch calls

Beside `send()`, `receive()` and `poll_events()`, on the same context, the same peers
and the same wire, are calls that move many messages at a time, written and read in the
library's memory, with no allocation for any of them (`mdp/batch.h`). Neither
set is the default: the single calls take any size and hand the application buffers of
its own; the batch calls send messages that are written into the library's memory, and
hand out received messages as views of it, for a message of one datagram (`claim()`) and for
a message of several blocks (`claim_message()`).

```cpp
std::optional<mdp::batch_sender> out = ctx.open_sender(peer);     // one per peer
std::array<mdp::completion, 32> ended;

const mdp::claim_result c = out->claim(62);                       // up to 62 free slots of capacity() bytes
for (mdp::send_slot& s : c.slots) {
    s.size = write_message(s.data);                               // 1 .. capacity()
}
const mdp::commit_result r = out->commit(c.slots.size());          // ids r.first .. r.first + r.count - 1

for (size_t i = 0, n = out->completed(ended); i < n; i++) {
    // ended[i].count ids from ended[i].first ended with ended[i].outcome
}

std::optional<mdp::batch_receiver> in = other.open_receiver();    // one per context
const std::span<const mdp::received_view> views = in->take(256, 10ms);
for (const mdp::received_view& v : views) {
    handle(v.peer, v.id, v.payload);                              // valid until released
}
in->release(views.size());                                        // the oldest first
```

[`examples/stream/`](../examples/stream/) is a complete pair of programs.

Opening an object makes the room its bounds allow, once: a sender for the slots it may
hold (`max_enqueued_messages`), the receiver for the views (`max_rx_queue`). The
memory of the messages themselves is that of the instance ("Sizes and bounds").

**Sending.**

- `claim(want)` makes the sender hold up to `want` free slots and returns them, oldest
  first; those claimed before and not committed are among them. With no slot, `status`
  says why: `queue_full`, `stopped`, `peer_blacklisted`, `datagram_exceeds_mtu`.
- `commit(n)` sends the first `n` slots held. It stops before a slot whose `size` is 0
  (`empty_message`) or above `capacity()` (`message_too_large`); that one and those
  after it stay held. A committed slot is the library's again. Ids are given at commit: `send()` and `commit()` draw from one
  sequence per peer in the order of the calls, and a slot never committed uses none.
- `completed()` returns how committed messages ended, as ranges of ids with one
  outcome (`delivered`, `timeout`, `refused_by_peer`, `peer_restarted`,
  `datagram_exceeds_mtu`). These messages make no events, and those of `send()` are
  not reported here; `message_state()` answers for both. With a timeout it waits for
  the first outcome and returns at once when none is awaited.
- `max_enqueued_messages` bounds the messages queued or unconfirmed and the slots held,
  for `send()` and `claim()` alike; it also bounds, for `claim()`, the committed
  messages that `completed()` has not reported. An application that never reads its
  outcomes gets `queue_full`; nothing is dropped.

**Receiving.**

- `take(max, timeout)` returns up to `max` messages not handed out before, from all
  peers in arrival order. Nothing is copied: a message of one datagram is read where it
  was received into, a larger one as the list of its blocks (memory of the context). The span is
  valid until the next `take()`, the bytes of a view until it is released.
- `release(n)` gives back the `n` oldest views held. A view held is a message waiting
  in the delivery queue: it keeps its peer's record from eviction and counts against `max_rx_queue` and
  `confirmation_hold_percent`, so an application that stops releasing is, to its
  senders, one that stops receiving.
- `receive()` may be called beside it: each message goes to one of the two. The room of
  what `receive()` took while views are held is freed when the views before it are
  released.

**Messages of several blocks.** A message larger than one datagram (`capacity()` bytes) is sent as blocks, and the
batch calls move it with no copy by the library on the way out and none on the way to the application:

```cpp
mdp::claim_message_result c = out->claim_message(1 << 20);        // all the blocks of a 1 MiB message, or none
for (const mdp::block_span& b : c.claim.blocks()) {
    read_file_into(b.data, b.size);                               // block b at blocks()[b], capacity() bytes but the last
}
const mdp::commit_result r = out->commit_message(c.claim);         // the id is r.first; the handle is empty now

for (const mdp::received_view& v : in->take(8, 10ms)) {
    ::pwritev(fd, reinterpret_cast<const iovec*>(v.blocks.data()), v.blocks.size(), offset); // no copy: block_view is an iovec
    // or: mdp::linearize(v, own_buffer) — one copy into the application's memory
}
in->release(...);
```

- `claim_message(bytes)` holds the blocks of a whole message for the peer, all or none, and returns a handle (`message_claim`)
  whose `blocks()` are where the application writes. `queue_full`: the blocks are not free now (the pool is shared by the peers,
  each guaranteed a part of it) or the peer holds `max_enqueued_messages`; nothing is kept. `message_too_large`: never
  admitted. `empty_message` for 0. A handle destroyed uncommitted gives its blocks back and uses no id. A message of one
  datagram is one slot, as `claim()` has it.
- `commit_message(claim, bytes)` sends it and returns its id; every transmission reads the same blocks. With `bytes` below
  the claim the blocks it does not need go back at once (a message whose size is known only when written: claim the
  largest); at most one datagram is copied into a slot, the one copy this call makes, counted. A refused commit leaves
  the handle held. The blocks go back when the message ends, before `completed()` reports it; the application holds
  no pointer into them after the commit.
- `take()` hands a message of several blocks out as one view: `size` bytes, `payload` empty, `blocks` the library's
  blocks in index order (one for a message of one datagram, which has `payload` as before). The bytes are valid until
  `release()`. The blocks are not adjacent; `pwritev()` and `writev()` take them as they are. A view held takes the blocks
  of the reassembly pool (`stats.memory.blocks_reassembly_in_use`) from new messages.
- `linearize(view, out)` is the only call that copies a message in this interface: into memory the application owns, counted
  (`copies.linearized_bytes`); `out` smaller than the message copies nothing and returns 0.
- What the library copies is in `stats.copies`: `in_bytes` (`send()`), `placed_bytes` (the engine puts the payload of each
  received datagram into its block: the one copy of the library that stays on the receiving side, between the kernel's
  receive buffer and the block), `out_bytes` (`receive()`) and `linearized_bytes`.

**Across restarts, stops and the end.** Committed messages that were sent and not
confirmed when the peer restarts end as `peer_restarted`; queued ones go to the new
run. Claimed slots and views stay as they are. A `commit()` is either wholly before the
stop of the context or returns `stopped` with nothing accepted, and after a
`stop(timeout)` that returned true every committed message has its outcome. A peer with
a sender open is not evicted. A sender or receiver object may outlive its context,
whose memory it keeps; `claim()` and `commit()` then return `stopped`. A sender object
destroyed gives back the slots it held; the outcomes it did not read are read by the
next sender of the peer.

## Sizes and bounds

The sizes of an instance are configuration keys, fixed when the context is made
(ranges and defaults: [config-keys.md](config-keys.md); a value outside its range
is `std::invalid_argument` from the constructor). They change speed and memory,
never what is delivered. The keys that choose between ways of doing the same work are
described together in [options.md](options.md). With $B$ = `block_size`:

- `receive_slots`: the messages one receive call takes. Memory, allocated and written by
  the constructor, on x86-64: with `receive_coalescing` (the default) $\min(N_{rx}, 64)$
  slots of 65535 + 96 bytes (about 4 MiB); without it $N_{rx} (B + 20 + 96)$ bytes
  (about 1.1 MiB at 1024 slots of 1 KiB blocks, 519 MiB at 65536 slots of 8 KiB).
- `send_slots`: the datagrams the engine prepares in one round and hands to
  `sendmmsg` (in several calls above 1024). Memory, allocated by the constructor:
  $N_{tx} (B + 20 + 208) + B + 20$ bytes (about 2.4 MiB at the default with 1 KiB
  blocks, 526 MiB at 65536 slots of 8 KiB). A round serves the confirmations and
  heartbeats of every peer, then the data of every peer, in the order of the peers'
  ids, until the slots are used up: with fewer slots than the busy peers need, the
  later ones wait for as long as the earlier ones have traffic. Datagrams a packet
  filter delayed take the slots a round left free.
- `max_data_datagrams_per_peer`, `max_confirmation_datagrams_per_peer`,
  `max_closing_datagrams_per_peer`: the datagrams for one peer in one round, of
  data (first transmissions, retransmissions, blocks), of confirmation entries
  ($B/8 - 2$ one-word entries each) and of closing notices ($B/8 - 1$ refused ids
  each). No memory of their own; what is left over goes in the next round.
- `max_datagrams_in_flight`: datagrams to one peer sent and not confirmed. It bounds
  what a burst puts into the receiver's socket buffer, and on a long path the rate:
  one limit per round trip (2048 datagrams of 1 KiB per 10 ms are 200 MB/s). Peers do
  not share it. `watermark_announce_ids` and `blocks_per_progress_report` are the
  counts after which the sender tells its watermark and the receiver the blocks it
  has. No memory of their own.
- `block_share_percent`: the share of the data datagrams of one peer in a round that
  the blocks of larger messages keep while a queued message waits (percent of
  `max_data_datagrams_per_peer`, one datagram at least). Within a round, for one peer:
  retransmissions, then queued messages in order of their ids are started with the
  rest of the round (a message of one datagram takes a datagram, a larger one only
  starts), then the blocks never sent take what is left. The order changes when
  a message is sent, never what is delivered. At the default a message of one
  datagram queued behind a 64 MiB message goes out in the next round, and the
  64 MiB message keeps 31 of every 62 datagrams while small ones wait; 100 sends every
  block of the started messages before the next queued message.
- `max_rx_held_datagrams`: the received datagrams a packet filter holds back at
  once; one it delays beyond that is dropped, counted `filter_rx_dropped`, and sent
  again by its sender. Nothing is allocated in advance; each held datagram costs its
  length and one node of an ordered map. What a filter delays on the way out is not
  bounded.
- `max_backoff_doublings` = $d$: the wait after the $k$-th send is the base times
  $2^{\min(k, d)}$, for data (`packet_retransmission_timeout`) and for
  refused ids (`peer_heartbeat_delay`) and for the repeats of confirmation entries
  (`confirmation_repeat_delay`, 0: `peer_heartbeat_delay`). With $R$ =
  `retransmission_retry_limit`, $t_0$ the timeout and $m = \min(R + 1, d)$, a
  message to a silent peer is given up after
  $t_0 (2^m - 1 + (R + 1 - m) 2^d)$: 76.6 s at the defaults. No memory.

## Threads

A context runs one thread of its own, the engine, named `mdp-engine`: it receives,
runs the protocol and sends. `engine_cpu` (see config-keys.md) pins it to one CPU;
`start()` throws `std::system_error` if the CPU does not exist or is not allowed,
and the context is then stopped: another `start()` throws `std::logic_error`.
Without the key the thread runs wherever the system puts it.

Every member function of `context` can be called from any thread.

- `send()`, `receive()`, `poll_events()`, `message_state()` and `message_states()` do
  not wait for the engine: messages, events and states cross by queues and atomics.
  Sends to one peer are serialised among themselves, and so are the callers of
  `receive()`, and of `poll_events()`.
- The batch calls do not wait for the engine either. One `batch_sender` or
  `batch_receiver` object is used by one thread at a time; objects of different peers,
  and every member of `context`, may be used beside it. `commit()` takes the peer's
  producer lock once for its batch, `take()` and `release()` the consumers' lock once.
- `stats_snapshot()`, `reset_peer()` and the checks of `stop()` run while the engine
  is between two pieces of work (it holds its lock while it handles what one receive
  call brought or while it prepares and sends one round, and lets a waiting call in
  next).
- Callbacks run on the engine thread (`on_peer_restarted` also on the thread in
  `reset_peer()`) with no lock held, and may call into the context, except for
  `stop()` and the destructor. The packet filter and `mtu_source` must not.
- While a callback, a log sink or the packet filter runs on the engine thread, the
  context receives and sends nothing: keep them short.

With nothing to do the engine, and a thread waiting in `receive()`, `take()`,
`completed()` or `poll_events()` with a timeout, first go on looking for `engine_spin` (50 us), giving
the processor at each turn to any thread that waits for it, and then sleep: the engine until a datagram arrives or work is queued for it, and one
millisecond at most, so what falls due by the clock (a retransmission, a heartbeat)
is found at the latest that much later and a context without traffic wakes once a
millisecond. `engine_idle=sleep` sleeps at once and saves the processor time of the
spin at the price of a wake-up; `engine_idle=spin` never sleeps, and the engine
takes a whole processor with or without traffic.

## Packet filter corruption

`mdp::loss_filter` can flip one random bit of the payload part of a datagram
(`tx_corrupt`, `rx_corrupt`, only datagrams of at least `corrupt_min_size`
bytes; seeded, so a seed reproduces which datagrams). The bit is flipped in a
copy, after the checksum was computed: with `checksum=crc32c` the receiver drops
the datagram (`malformed_checksum`) and the sender retransmits it; with
`checksum=off` the application receives the changed bytes. A custom filter does
the same by returning `filter_verdict::corrupt_bit`.

## Packet filter scripts

Besides the seeded probabilities, `mdp::loss_filter_config` takes scripted faults, which need no seed and give the
same verdicts on every run. `tx_script` and `rx_script` are lists of `mdp::fault_rule`. The data datagrams of a
direction (confirmations and heartbeats are not counted; resends are) are numbered from 1 in the order the filter
sees them, and a rule `{action, first, count, period, delay}` applies to the datagram at position p when
`p >= first` and `(p - first) < count` (with `period` > 0: `(p - first) % period < count`). The actions are `drop`,
`duplicate` (a copy follows after `delay`) and `delay` (the datagram is held back by `delay`, so it arrives behind the
ones sent meanwhile). A single drop is `{drop, n}`, a burst of k is `{drop, n, k}`, every n-th datagram is
`{drop, n, 1, n}`, a copy of every n-th is `{duplicate, n, 1, n}`, and a reorder window is `{delay, 2, 1, w, t}`.
`tx_outage` and `rx_outage` drop every datagram of the direction, of any class, for that long from the first data
datagram. `loss_filter::tx_counts()` also reports when the filter dropped its first and its last datagram
(`first_drop_ns`, `last_drop_ns`, nanoseconds of `steady_clock`).

## Example

`examples/echo/server.cc` and `examples/echo/client.cc` are a complete echo
pair on the single calls; they include nothing but the public headers. Larger ones, a
stream, a file copy, a chat and a server of file blocks, are in [../examples/](../examples/README.md).
