# Library API

Describes what the library does today. Headers: `include/mdp/context.h`
(entry point), `include/mdp/config.h`, `include/mdp/messages.h`,
`include/mdp/stats.h`; the comments in them are the reference. Configuration
keys: [config-keys.md](config-keys.md). Statistics: [statistics.md](statistics.md).

**IPv4 only.** Addresses and peers are IPv4 UDP endpoints; a context refuses an
IPv6 listen address.

## What is final and what is not

| Area | State |
| --- | --- |
| `context`, `start`, `stop`, `stats_snapshot`, errors, logging | complete |
| `connect`, `disconnect`, `blacklist`, `peers(active\|connected\|all)`, `peer` | complete, except that nothing is ever evicted: a peer that is not pinned keeps its record, and `config::on_peer_evicted` is never called |
| `send`, `send_batch` | complete: one copy of the payload into library storage, one id per (message, peer) |
| `receive` | complete; messages arrive from all peers in arrival order, duplicates are not removed |
| `poll_events`: `received_by_peer` | produced when the peer confirms receipt |
| `poll_events`: `delivered_by_peer`, `timeout` | declared, never produced |
| `message_state`, `message_states` | `unknown`, `queued`, `sent`, `received_by_peer`; `delivered_by_peer` and `timed_out` are never reported |
| `config::from_string`, `from_dict`, `to_string` | complete; some keys are `reserved` (see config-keys.md) |
| `config::filter` (packet filter hook) | declared; a context built with it set throws `std::invalid_argument` |

## Behaviour of the data path

Data messages are sent once: nothing is retransmitted, duplicates are not
detected, and a message must fit one packet (`max_message_size`, at most 1024
bytes). A message the network loses is never received and never produces an
event. The receiver confirms every data datagram it gets.

## Peers

A peer is a remote address. `connect()` creates it if needed and pins it;
a datagram from an unknown address creates an unpinned peer. `peers(active)`
lists peers a datagram arrived from within `peer_heartbeat_timeout`;
`peers(connected)` the pinned ones; `peers(all)` every record, blacklisted ones
included. `blacklist(address)` makes the context drop the datagrams of that
address without any reply and makes `send()` to it fail with `peer_blacklisted`.

## Sending and receiving

`send(peer, payload)` copies the payload and returns `{peer, id, status}`; the
sender thread transmits it later. Ids to one peer are 1, 2, 3, ... in the order
of the calls (calls from several threads are serialised per peer). A message to
several peers (`send(span<peer_id>, payload)`, `send_batch`) is copied once and
gets an independent id and independent events per peer. `status` is `queue_full`
when `max_enqueued_messages` messages already wait for that peer: try again
later.

`receive(out, max, timeout)` and `poll_events(out, max, timeout)` append to a
vector; with timeout 0 they only look, otherwise they wait for the first item.
Both queues are bounded (`max_enqueued_messages` per peer for received messages,
`max_pending_events`); beyond the bound received messages are dropped and the
oldest events discarded, with one warning in the log. Nothing is delivered by
callback.

`message_state(peer, id)` reports where a message is; the last
`max_tracked_messages` ids per peer are tracked, older ones read `unknown`.

## Threads

Every member function of `context` can be called from any thread. Calls on the
same peer or queue are serialised by mutexes; statistics are read without
stopping the library threads.

## Example

`examples/echo_server.cc` and `examples/echo_client.cc` are a complete echo
pair; they include nothing but the public headers.
