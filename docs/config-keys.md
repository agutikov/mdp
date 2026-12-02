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
| `peer_heartbeat_timeout` | duration, `<n>ms` or `<n>s` | `10s` | applied | How long a peer may stay silent before it is no longer listed as active and, if unpinned and idle, is evicted |
| `max_confirmation_delay` | duration, `<n>ms` or `<n>s` | `10ms` | reserved | Longest time a received message waits before it is confirmed |
| `packet_retransmission_timeout` | duration, `<n>ms` or `<n>s` | `200ms` | applied | Time after which an unconfirmed data packet is sent again; each further wait doubles, up to 64 times this value |
| `retransmission_retry_limit` | integer | `10` | applied | Retransmissions of a data packet before the message is reported as timed out (0: never retransmit) |
| `delivered_repeats` | integer | `5` | applied | Times a delivered confirmation is sent again after its first send (nothing acknowledges it); repeats back off like confirmations |
| `delivery_timeout` | duration, `<n>ms` or `<n>s` | `60s` | applied | How long after a message was confirmed as received the sender waits for the delivered confirmation before reporting delivery_timeout |
| `checksum` | text | `crc32` | applied | Datagram checksum: crc32 (computed and checked) or off (neither); both ends should agree |
| `max_message_size` | bytes, optional `K`/`M`/`G` suffix | `16777216` | applied | Largest message accepted by send() and, announced by a sender, by the receiver; 1 to 4294967295; a message that does not fit one datagram is sent as blocks |
| `min_packet_size` | bytes, optional `K`/`M`/`G` suffix | `64` | applied | Smallest datagram accepted as a block of a larger message (bounds the number of blocks a peer can announce); at least 52 and at most max_packet_size |
| `max_packet_size` | bytes, optional `K`/`M`/`G` suffix | `1472` | applied | Largest datagram: UDP payload, 20-byte header included (1472 fills an Ethernet MTU of 1500); a message is cut into blocks of this size; both ends should use the same value; at most 65507 |
| `max_enqueued_messages` | integer | `100000` | applied | Messages to one peer that are queued or sent and not yet confirmed as received; beyond it send() fails with queue_full |
| `max_enqueued_packets` | integer | `65536` | applied | Largest span between the last message sent to a peer and its watermark; further messages wait in the queue (bounds the state both ends keep) |
| `max_incomplete_messages` | integer | `1024` | applied | Messages being reassembled, all peers together; beyond it blocks of new messages are dropped unconfirmed and the sender retransmits |
| `max_reassembly_bytes` | bytes, optional `K`/`M`/`G` suffix | `67108864` | applied | Memory of the messages being reassembled (message sizes and bitmaps), all peers together; at least max_message_size; beyond it blocks of new messages are dropped unconfirmed |
| `reassembly_timeout` | duration, `<n>ms` or `<n>s` | `30s` | applied | An incomplete message that received no new block for this long is dropped; it should exceed 64 times packet_retransmission_timeout |
| `max_pending_confirmations` | integer | `1000000` | applied | Confirmations one peer may leave unacknowledged (not passed by its watermark); more means the peer does not acknowledge and the instance stops with confirmations_overflow |
| `max_rx_queue` | integer | `100000` | applied | Received messages waiting for receive(), all peers together; beyond it data packets are dropped unconfirmed and the sender retransmits |
| `max_tracked_messages` | integer | `100000` | applied | Messages per peer whose state message_state() can report; older ones read as unknown |
| `max_pending_events` | integer | `100000` | applied | Events waiting for poll_events(); beyond it the oldest are dropped |
| `socket_receive_buffer` | bytes, optional `K`/`M`/`G` suffix | `16777216` | applied | Kernel receive buffer of the UDP socket in bytes (the kernel may cap it) |
| `socket_send_buffer` | bytes, optional `K`/`M`/`G` suffix | `16777216` | applied | Kernel send buffer of the UDP socket in bytes (the kernel may cap it) |
| `receiver_cpu` | CPU number or `any` | `any` | applied | CPU the receiver thread is pinned to (any: not pinned); start() fails if the CPU is not allowed |
| `sender_cpu` | CPU number or `any` | `any` | applied | CPU the sender thread is pinned to (any: not pinned); start() fails if the CPU is not allowed |
