# Statistics and logging

## Statistics

`context::stats_snapshot()` (`include/mdp/stats.h`) returns a copy of the
counters and gauges of the instance and of every peer. It is safe to call from
any thread at any time, also after `stop()`.

- **Counters** only grow. Each is a relaxed atomic added to by the thread that
  sees the event, so one snapshot of a running instance is not one instant: a
  datagram can show in `tx_packets` after it shows in its class. What the engine
  counts, in the totals and per peer, is read between two pieces of its work, so
  the two are of one moment. After `stop()` the identities below are exact.
- **Gauges** are the amount of state that exists now: pending transmissions,
  pending confirmations, incomplete messages, delivery queue length, and per
  peer `ccmid` / `pccmid` (the watermarks), `path_mtu` and `mtu_refused`. The instance gauges
  are the sums over the peers (not the peer-only ones). Gauges of the protocol state are read between two pieces of the
  engine's work; the others are mirrored by the thread that changes them.
- **Packet classes.** A sent datagram is `data`, `confirmation` (service packet
  with confirmation entries), `heartbeat` (service packet with only the
  watermark) or `closing` (the notice of an instance that is stopping). A received datagram is one of those, `other` (service packet of an
  unknown type) or `malformed`. Hence
  `tx_packets = tx_data + tx_confirmation + tx_heartbeat + tx_closing` and
  `rx_packets = rx_data + rx_confirmation + rx_heartbeat + rx_closing + rx_other + rx_malformed`,
  and the same for bytes (whole datagrams, header included).
- **Stopping** (see [api.md](api.md#stopping)): `messages_refused_closing` counts the data datagrams of new
  messages refused while the instance is closing (not stored, not confirmed; a retransmission counts again),
  `peers_refused_closing` the datagrams from an address with no peer record dropped meanwhile,
  `messages_dropped_at_stop` the confirmed messages that were still queued when the application budget of
  `stop()` ran out, and `messages_refused_by_peer` the messages this instance sent that a closing peer refused
  (known not delivered; an outcome of its own next to confirmed, timed out and ended by a restart).
- **Malformed** datagrams are counted by reason and dropped: `malformed_short_header`,
  `malformed_size_exceeds_datagram`, `malformed_confirmation_size`,
  `malformed_flags`, `malformed_checksum`, `malformed_id`,
  `malformed_empty_message`, `malformed_block`. Each malformed datagram has exactly one reason; it
  is never read beyond the bytes received, never confirmed, never delivered and
  never creates a peer (see [protocol.md](protocol.md) for the rules).
- **Per peer.** A peer's counters count the datagrams attributed to it: those sent to it, and those received from its
  address. A datagram from an address that has no peer record and gets none (a malformed one, which never makes a record,
  a closing notice, or one dropped because the instance is closing or no peer is free) is counted for the instance only,
  so the sum over the peers can be below the instance total.
- **Delivery.** `messages_delivered` counts the messages handed to the application, by
  `receive()` or `batch_receiver::take()`; `delivery_queue_length` is the received messages
  still waiting for it, the views taken and not released, and what `receive()` took behind
  such views.
- **Reliability.** `retransmissions_data` counts data datagrams sent again (they
  are also in `tx_data_packets` and `messages_sent`; first sends are
  `messages_sent - retransmissions_data`); `messages_timed_out` messages given up;
  `messages_confirmed` the messages the peer confirmed (event `delivered`; do not read it
  as `messages_delivered`, which counts what was handed to the application on this side);
  `confirmations_ignored` entries
  for messages that were not waiting (repeats, late ones);
  `filter_tx_dropped`, `filter_rx_dropped`, `filter_duplicated`, `filter_corrupted`, `filter_delayed` what a packet filter did; `peers_evicted` idle peers removed; `peers_restarted` peers recognised as a new run (a greater incarnation) and `messages_peer_restarted` the messages that ended because of it (outcome unknown); `stale_incarnation` confirmations dropped because they come from an older run of the peer or answer an older run of this instance; `duplicates_dropped`, `stale_dropped`, `rx_queue_full`, `reordered_seen`
  on the receiving side; `window_anomalies` is expected to stay 0.
- **Decided datagrams.** `tx_decided_packets` / `tx_decided_bytes` count the datagrams the
  sender decides to send, taken when it prepares them, before the packet filter: a datagram the
  filter drops is counted, a copy it makes is not. `tx_decided_retransmission_packets` /
  `tx_decided_retransmission_bytes` are the data datagrams among them that were sent again, so the
  retransmitted share is `tx_decided_retransmission_bytes / tx_decided_bytes`;
  `tx_decided_early_retransmission_packets` are those of them sent again before their timer. With a filter,
  `tx_packets = tx_decided_packets - filter_tx_dropped + filter_duplicated` (tx direction); without
  one the `tx_*` counters equal the decided ones.
- **Large messages.** A message larger than one datagram is sent as blocks;
  each block is a data datagram (`tx_data_packets`, `rx_data_packets`,
  `messages_sent`, `messages_received` count datagrams, so they count blocks
  too). `blocks_sent` / `blocks_retransmitted` count the block datagrams sent
  (the second a subset of the first and of `retransmissions_data`);
  `blocks_received` the well-formed ones received; `blocks_duplicate` blocks
  that were already present; `blocks_mismatch` and `blocks_oversized` blocks
  dropped because their message size disagrees with earlier blocks or exceeds
  `max_message_size`;
  `blocks_dropped_limit` blocks of a new message dropped unconfirmed because
  `max_incomplete_messages` or `max_reassembly_bytes` was reached;
  `reassemblies_expired` incomplete messages released after
  `reassembly_timeout`. The gauges `incomplete_messages` and `reassembly_bytes`
  are the messages being reassembled and the memory they hold; the second never
  exceeds `max_reassembly_bytes`.
- **Memory** (`memory`, instance only; [memory.md](memory.md)): the budget (`limit_bytes`, `region_bytes`, the time to
  write it, `start_ns`), what the plan made of it (`peers_max`, `peer_unit_bytes`, `span`, `slots`, `block_bytes`,
  `max_message_size`, `max_send_message_size`, ...) and, for each pool, what is handed out now, the most it was and how many
  requests it refused (`peers_in_use` / `peers_high_water`, `slots_in_use` / `slots_high_water` / `slots_refused`,
  `blocks_send_in_use` / `blocks_send_high_water` / `blocks_send_refused`, the same three for `blocks_reassembly`,
  `records_in_use` / `records_high_water` / `records_refused`). The counters `peers_refused_limit` (datagrams of an address
  that has no peer when `max_peers` peers exist, and `connect()` calls), `messages_refused_memory` (`send()` or
  `claim_message()` answered `queue_full` for lack of slots, blocks or records) and `window_span_dropped` (data datagrams
  dropped unconfirmed for an id above the window) say what was refused for memory. `delivery_blocks_refused` is expected to
  stay 0.
- **Copies** (`copies`, instance only; [memory.md](memory.md), "Blocks and copies"): the bytes of payload the library copied,
  by kind. `in_bytes`: `send()` into slots and blocks, and a `commit_message()` of at most one datagram out of a claim of
  several blocks; `placed_bytes`: the engine's copy of each received datagram into its slot or block (every received
  payload byte, once); `out_bytes`: `receive()` into the buffers it returns; `linearized_bytes`: `linearize()`. A message
  sent through `claim_message()` and taken with `take()` adds to `placed_bytes` only.
- Socket batching: `recvmmsg_datagrams / recvmmsg_calls` and
  `sendmmsg_datagrams / sendmmsg_calls` are the mean batch fill.
- **Datagram size and the MTU.** `peers_refused_mtu` counts the times a peer was refused for
  data because the largest datagram does not fit its path (at `connect()`, at the first datagram
  from it, or after the kernel refused a datagram); `datagrams_refused_mtu` the datagrams the kernel
  refused as larger than the path MTU (`EMSGSIZE`: not sent, never fragmented);
  `messages_datagram_exceeds_mtu` the messages that ended for it (event and state
  `datagram_exceeds_mtu`, outcome unknown). Per peer, `path_mtu` is the MTU of the route found at
  `connect()` or at the first datagram (0: not known) and `mtu_refused` is 1 while the peer is
  refused. See [api.md](api.md), "Datagram size and the MTU".
- **Socket sizes** (`socket`, instance only): `max_datagram_on_wire` and `interface_mtu` are
  the largest datagram on the wire (28 + 20 + `block_size`) and the MTU of the interface the
  instance is bound to (0: bound to every address, or not known); `socket_receive_buffer` and
  `socket_send_buffer`, the sizes the kernel accepted for the configuration keys
  of the same names, read back after setting them. Linux caps a request at
  `net.core.rmem_max` / `net.core.wmem_max` without an error (and keeps as much
  again for its bookkeeping, which `getsockopt()` shows doubled); when it accepted
  less than the configuration asked, the instance logs a warning at construction. A full receive
  buffer drops datagrams in the kernel, where no counter of the instance sees
  them (the host's `Udp: RcvbufErrors` in `/proc/net/snmp` does).

## Timing

Off by default: with `latency_histograms=false` and `message_trace_capacity=0` nothing is
stamped, stored or allocated for timing (the tests `timing` and `timing_alloc` hold it), and
`stats.latency_histograms` is false, which is how a zero in `latency` reads: not measured.

- **Stamps.** All are `steady_clock` readings the library takes anyway: the `send()` call,
  the start of the round of sends that takes the message from its queue for its first
  datagram (the call itself if it came later), the moment the engine handles the peer's
  confirmation (the event `delivered`; the application sees it at `poll_events()` or
  `completed()`, later), the moment a received message enters the receive queue, and the
  `receive()` or `take()` that hands it out. The messages of one `commit()` share the stamp of
  the call. The two stamps taken while datagrams are handled (confirmation, queue entry) are
  the time of the receive call that brought them, as coarse as the handling of one call.
- **Histograms** (`latency_histograms=true`): per peer and for the instance (evicted peers
  included), four kinds in `latency`: `queue_wait` (call to first datagram), `confirm` (call to
  confirmation), `network` (first datagram to confirmation) of the messages the peer confirmed, so
  that for every message `confirm = queue_wait + network` and the three `sum_ns` agree exactly;
  and `receive_wait` (receive queue entry to `receive()` or `take()`) of the messages handed out. A message that
  was not confirmed (timed out, ended by a restart, refused by a closing peer, ended by a path that cannot carry a
  datagram) is in none of the first three. Each summary
  has `count`, `sum_ns`, `p50_ns`, `p95_ns`, `p99_ns`, `p999_ns` and `max_ns`. The histogram is
  `mdp/histogram.h`: 512 buckets, 8 sub-buckets per power of two, 4 KiB per histogram (16 KiB per
  peer, as much for the instance), fixed whatever the number of samples. A percentile is never
  below the true value and less than 12.5 % above it; the maximum and the sum are exact. Recording is a few
  relaxed atomic additions per sample, no lock and no allocation; a snapshot taken while the
  instance runs is not one instant (its count is the sum of the buckets it read).
- **Message trace** (`message_trace_capacity` = records): a ring of the last records, one per
  message that reached an outcome at the sender (`confirmed`, `timed_out`, `peer_restarted`,
  `refused_by_peer`, `datagram_exceeds_mtu`) and one
  per message `receive()` or `take()` handed out (`received`), each with its stamps in nanoseconds of
  `steady_clock` (see `message_record`). `context::message_trace(out)` appends the records,
  oldest first. A full ring overwrites its oldest record; `trace.records`, `trace.capacity` and
  `trace.overwritten` say how many were written, held and lost. Memory is fixed at capacity times
  the record size; the ring is written under one short lock.
- The CSV time series carries counters and gauges only; the summaries are in the JSON document.

## Recovery

Off by default: with `recovery_histograms=false` nothing is tracked or stored for recovery, and
`stats.recovery_histograms` is false, which is how a zero in `recovery` reads: not measured. With it on, the
sender's window reports what it learns about loss (it only learns that a confirmation did not come) and the
receiver the distance of reordering, in `recovery`, per peer and for the instance (evicted peers included):

- `retransmission_latency` (nanoseconds): one sample per data datagram sent again, the time since its previous
  transmission. By its timer that is at least the retransmission timeout in force, `packet_retransmission_timeout`
  times 2 to the power of the number of earlier retransmissions by the timer (`max_backoff_doublings` at most); an early one
  (`tx_decided_early_retransmission_packets`) comes before it, and the timer after an early one is timed from the
  transmission before that.
- `retry_count`: one sample per message that reached an outcome at the sender (confirmed, timed out, ended by
  a restart, a path that cannot carry a datagram, a refusal by a closing peer): its retransmissions, the blocks of a larger message
  together. The count of samples is `messages_confirmed + messages_timed_out +
  messages_peer_restarted + messages_datagram_exceeds_mtu + messages_refused_by_peer`; after a drain their sum is
  `tx_decided_retransmission_packets`.
- `block_retry_count`: one sample per transmitted block of such a larger message: how often it was sent again.
- `recovery_time` (nanoseconds): one sample per recovery episode, from the first transmission of the first datagram
  that had to be sent again (by its timer or early, so an episode can be shorter than the timeout) to the confirmation that left no message with a retransmission pending (overlapping
  losses are one episode); an episode in which a message was given up or ended by a restart is counted in
  `episodes_unrecovered` instead.
- `reorder_distance`: one sample per new message that arrived with an id below the highest seen (`reordered_seen`):
  highest id seen minus its id.

Each summary has the fields of the latency summaries (without `_ns` for the two counts of tries and distances):
`count`, `sum`, `p50`, `p95`, `p99`, `p999`, `max`; the histogram is `mdp/histogram.h`, so values below 8 are exact
and larger ones are less than 12.5 % above the true value (a recovery time or a retransmission latency is in
nanoseconds, and larger than 8). The five histograms take 20 KiB per peer and as much for the instance, fixed;
a sample is a few relaxed atomic additions. The window itself stays a state machine: it hands what it learns to
an observer, and with no observer it tracks nothing. The scripted faults of `mdp::loss_filter` give these
metrics known values (`tests/test_recovery.cc`).

## Machine-readable output

- `mdp::stats_to_json(stats)` returns one JSON document.
- `mdp::stats_csv_writer` writes a CSV time series: the caller calls
  `write(snapshot)` once per interval; the first call writes the header. Each
  call writes one `instance` row and one `peer` row per peer. The column order
  is fixed; the first column is the schema version.
- `docs/stats-schema.json` is the JSON Schema of the document and lists the CSV
  columns under `x-csv-columns`. It is generated from `include/mdp/stats.h` by
  `tools/gen_stats_schema.py`; `tools/gen_stats_schema.py --check` fails when
  it is out of date. Any added, removed or renamed field changes
  `MDP_STATS_SCHEMA_VERSION`.

## Logging

Logging goes through [spdlog](https://github.com/gabime/spdlog); `config::log`
holds a level and an optional logger.

- Each instance writes to its own `spdlog::logger`, named by the local address
  and port of the instance (`127.0.0.1:5000`). It is not registered with spdlog
  and the spdlog default logger is never used or changed.
- `log.logger` (optional) is a template: the instance logger is a clone of it,
  sharing its sinks, flush policy and error handler, with its own name and the
  level `log.level`. Several instances may be given the same logger, so one
  file or one application sink collects all of them; spdlog's `_mt` sinks
  serialize the calls. Without `log.logger` the sink is a colored stderr sink.
- Levels are spdlog's: `trace`, `debug`, `info` (default), `warn`, `error`,
  `critical`, `off`. `log_level` in the string form accepts these names (and
  spdlog's other spellings, `warning`, `err`).
- Every message starts with its component in brackets (`[context]`, `[peers]`,
  `[sender]`, `[events]`); the line format is the sink's pattern.
- `trace` lines (one per datagram and per `sendmmsg` call) exist only in a
  library built with `meson setup build -Dmdp_trace=true`, which sets
  `SPDLOG_ACTIVE_LEVEL` to trace for the library; otherwise they are compiled
  out, `trace` behaves as `debug` and `mdp::trace_compiled()` returns false.
- At `warn`, a peer whose data is dropped as stale (ids at or below its watermark) is reported at the 1st, 16th, 256th ... drop: "dropped N stale datagrams from X": late retransmissions of messages the peer gave up, or a restarted peer whose clock stepped back so that its new run looks older; `stale_dropped` counts every such drop. A peer recognised as a new run is reported once ("started a new run"); confirmations of an older run of a peer are reported at the 1st, 16th, 256th ... drop ("of an older run"). See [api.md](api.md#peers).
- The library never prints anywhere else.
