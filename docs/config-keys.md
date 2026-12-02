# Configuration keys

Generated from `include/mdp/config.h` by `tools/gen_config_docs.py`; do not edit.

`mdp::config::from_string()` reads `key=value` pairs separated by newlines or `;`
(a line starting with `#` is a comment); `from_dict()` takes the same keys and
values in a map; `to_string()` / `to_dict()` write every key. Keys that are not
given keep the default. Status `applied` means the value changes what the library
does; `reserved` means it is accepted and stored but not used yet.

| Key | Type | Default | Status | Meaning |
| --- | --- | --- | --- | --- |
| `listen` | IPv4 `ip:port` | `0.0.0.0:0` | applied | Local IPv4 address and port to bind; port 0 lets the system choose |
| `log_level` | log level | `info` | applied | Log level: off, error, warn, info, debug, trace (also critical); trace lines exist only in a library built with mdp_trace=true |
| `peer_start_heartbeat_timeout` | duration, `<n>ms` or `<n>s` | `30s` | reserved | How long a newly connected peer may stay silent before it is considered lost |
| `peer_heartbeat_delay` | duration, `<n>ms` or `<n>s` | `100ms` | applied | Interval between service packets to a peer and base of the confirmation retransmission back-off |
| `peer_heartbeat_timeout` | duration, `<n>ms` or `<n>s` | `10s` | reserved | How long a known peer may stay silent before it is considered lost |
| `max_confirmation_delay` | duration, `<n>ms` or `<n>s` | `10ms` | reserved | Longest time a received message waits before it is confirmed |
| `packet_retransmission_timeout` | duration, `<n>ms` or `<n>s` | `200ms` | reserved | Time after which an unconfirmed data packet is sent again |
| `retransmission_retry_limit` | integer | `10` | reserved | Retransmissions of a data packet before the message is reported as timed out |
| `checksum` | text | `crc32` | applied | Datagram checksum: crc32 (computed and checked) or off (neither); both ends should agree |
| `max_message_size` | bytes, optional `K`/`M`/`G` suffix | `1024` | applied | Largest message payload accepted by send(); at most 1024 (one packet) in this version |
| `min_packet_size` | bytes, optional `K`/`M`/`G` suffix | `64` | reserved | Smallest datagram payload used when packets are packed |
| `max_packet_size` | bytes, optional `K`/`M`/`G` suffix | `1024` | reserved | Largest datagram payload |
| `max_enqueued_messages` | integer | `100000` | applied | Messages waiting to be sent to one peer, and received messages waiting for the application from one peer; beyond it send() fails with queue_full and received messages are dropped |
| `max_enqueued_packets` | integer | `65536` | reserved | Datagrams prepared for the kernel at once |
| `max_tracked_messages` | integer | `100000` | applied | Messages per peer whose state message_state() can report; older ones read as unknown |
| `max_pending_events` | integer | `100000` | applied | Events waiting for poll_events(); beyond it the oldest are dropped |
| `socket_receive_buffer` | bytes, optional `K`/`M`/`G` suffix | `16777216` | applied | Kernel receive buffer of the UDP socket in bytes (the kernel may cap it) |
| `socket_send_buffer` | bytes, optional `K`/`M`/`G` suffix | `16777216` | applied | Kernel send buffer of the UDP socket in bytes (the kernel may cap it) |
