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
- **Malformed** datagrams are counted by reason (`malformed_short_header`,
  `malformed_size_exceeds_datagram`, `malformed_confirmation_size`;
  `malformed_flags` and `malformed_checksum` exist and read 0). Counting does
  not change what happens to the datagram: it is still handled by the rules of
  its flags, so a malformed datagram is not dropped yet.
- **Per peer.** A peer's counters count the datagrams attributed to it. The sum
  over peers can be below the instance total (see `include/mdp/stats.h`).
- **Delivery.** `messages_delivered` counts the messages `receive()` returned;
  `delivery_queue_length` is the received messages still waiting for it.
- **Not produced yet** and reading 0: `messages_confirmed_delivered`,
  `messages_timed_out`, `retransmissions_data`, `duplicates_dropped`,
  `reordered_seen`, `pending_transmissions`, `incomplete_messages`. A duplicate
  datagram counts as one more received datagram and, as long as there is no
  duplicate detection, as one more message for the application.
- Socket batching: `recvmmsg_datagrams / recvmmsg_calls` and
  `sendmmsg_datagrams / sendmmsg_calls` are the mean batch fill.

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

`config::log` selects the level and the sink of one instance.

- Levels: `off`, `error`, `warn`, `info` (default), `debug`, `trace`.
  A line is written when its level is at or below the configured one.
- Line: `<UTC timestamp, microseconds> <level> <instance> <component> <message>`,
  the instance being its local address and port.
- Sink: `log.callback` if set (called from library threads, one call at a time
  per instance), else `log.file` (appended to), else stderr. An unopenable file
  makes the constructor throw.
- `trace` lines (one per datagram and per `sendmmsg` call) exist only in a
  library built with `meson setup build -Dmdp_trace=true`; in other builds
  `trace` behaves as `debug` and `mdp::trace_compiled()` returns false, so the
  hot paths carry no check for it.
- The library never prints anywhere else; `mdp_peer` takes the level from
  `MDP_LOG_LEVEL` and prints its once-a-second state from a snapshot.
