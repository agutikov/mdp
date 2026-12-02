# Statistics and logging

Describes what the library does today.

## Statistics

`context::stats_snapshot()` (`include/mdp/stats.h`) returns a copy of the
counters and gauges of the instance and of every peer. It is safe to call from
any thread at any time, also after `stop()`.

- **Counters** only grow. Each is a relaxed atomic added to by the thread that
  sees the event, so one snapshot of a running instance is not one instant: a
  datagram can show in `tx_packets` after it shows in its class. After `stop()`
  the identities below are exact.
- **Gauges** are the amount of state that exists now: pending transmissions,
  pending confirmations, incomplete messages, delivery queue length, and per
  peer `ccmid` / `pccmid` (the watermarks). The instance gauges are the sums
  over the peers. Gauges that sit behind a lock are read under it; the others
  are mirrored by the thread that changes them.
- **Packet classes.** A sent datagram is `data`, `confirmation` (service packet
  with confirmation entries) or `heartbeat` (service packet with only the
  watermark). A received datagram is one of those, `other` (service packet of an
  unknown type) or `malformed`. Hence
  `tx_packets = tx_data + tx_confirmation + tx_heartbeat` and
  `rx_packets = rx_data + rx_confirmation + rx_heartbeat + rx_other + rx_malformed`,
  and the same for bytes (whole datagrams, header included).
- **Malformed** datagrams are counted by reason and dropped: `malformed_short_header`,
  `malformed_size_exceeds_datagram`, `malformed_confirmation_size`,
  `malformed_flags`, `malformed_checksum`, `malformed_id`,
  `malformed_empty_message`, `malformed_block`. Each malformed datagram has exactly one reason; it
  is never read beyond the bytes received, never confirmed, never delivered and
  never creates a peer (see [protocol.md](protocol.md) for the rules).
- **Per peer.** A peer's counters count the datagrams attributed to it. The sum
  over peers can be below the instance total (see `include/mdp/stats.h`).
- **Delivery.** `messages_delivered` counts the messages `receive()` returned;
  `delivery_queue_length` is the received messages still waiting for it.
- **Reliability.** `retransmissions_data` counts data datagrams sent again (they
  are also in `tx_data_packets` and `messages_sent`; first sends are
  `messages_sent - retransmissions_data`); `messages_timed_out` messages given up;
  `messages_confirmed_received` / `messages_confirmed_delivered` the first
  received / delivered confirmation of a message; `confirmations_ignored` entries
  for messages that were not waiting (repeats, late ones);
  `filter_tx_dropped`, `filter_rx_dropped`, `filter_duplicated`, `filter_corrupted`, `filter_delayed` what a packet filter did; `peers_evicted` idle peers removed; `peers_restarted` peers recognised as a new run (a greater incarnation) and `messages_peer_restarted` the messages that ended because of it (outcome unknown); `stale_incarnation` confirmations dropped because they come from an older run of the peer or answer an older run of this instance; `messages_delivery_timed_out` received messages whose delivered confirmation did
  not come; `duplicates_dropped`, `stale_dropped`, `rx_queue_full`, `reordered_seen`
  on the receiving side; `window_anomalies` is expected to stay 0.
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
- Socket batching: `recvmmsg_datagrams / recvmmsg_calls` and
  `sendmmsg_datagrams / sendmmsg_calls` are the mean batch fill.
- **Socket sizes** (`socket`, instance only): `socket_receive_buffer` and
  `socket_send_buffer`, the sizes the kernel accepted for the configuration keys
  of the same names, read back after setting them. Linux caps a request at
  `net.core.rmem_max` / `net.core.wmem_max` without an error (and keeps as much
  again for its bookkeeping, which `getsockopt()` shows doubled); when it accepted
  less than the configuration asked, the instance logs a warning at construction. A full receive
  buffer drops datagrams in the kernel, where no counter of the instance sees
  them (the host's `Udp: RcvbufErrors` in `/proc/net/snmp` does).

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
- At `warn`, a peer whose data is dropped as stale (ids at or below its watermark) is reported at the 1st, 16th, 256th ... drop: "dropped N stale datagrams from X": late retransmissions of messages the peer gave up, or a restarted peer whose clock stepped back so that its new run looks older; `stale_dropped` counts every such drop. A peer recognised as a new run is reported once ("started a new run"); confirmations of an older run of a peer are reported at the 1st, 16th, 256th ... drop ("of an older run"). See `include/mdp/context.h`, "Peers".
- The library never prints anywhere else; `mdp_peer` takes the level from
  `MDP_LOG_LEVEL` and prints its once-a-second state from a snapshot.
