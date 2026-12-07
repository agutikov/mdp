# Configuration keys

Generated from `include/mdp/config.h` by `tools/gen_config_docs.py`; do not edit.

`mdp::config::from_string()` reads `key=value` pairs separated by newlines or `;`
(a line starting with `#` is a comment); `from_dict()` takes the same keys and
values in a map; `to_string()` / `to_dict()` write every key. Keys that are not
given keep the default. Status `applied` means the value changes what the library
does; `reserved` means it is accepted and stored but not used yet.
A duration of a hundred years or more counts as never: it is held there (for
`peer_heartbeat_delay` and `packet_retransmission_timeout`, whose waits double
`max_backoff_doublings` times, at that fraction of it), and a warning says so.

| Key | Type | Default | Status | Meaning |
| --- | --- | --- | --- | --- |
| `listen` | IPv4 `ip:port` | `0.0.0.0:0` | applied | Local IPv4 address and port to bind; port 0 lets the system choose |
| `log_level` | log level | `info` | applied | Log level: off, error, warn, info, debug, trace (also critical); trace lines exist only in a library built with mdp_trace=true |
| `peer_start_heartbeat_timeout` | duration, `<n>ms` or `<n>s` | `30s` | reserved | How long a newly connected peer may stay silent before it is considered lost |
| `peer_heartbeat_delay` | duration, `<n>ms` or `<n>s` | `100ms` | applied | Interval between service packets to a peer and base of the confirmation retransmission back-off |
| `peer_heartbeat_timeout` | duration, `<n>ms` or `<n>s` | `10s` | applied | How long a peer may stay silent before it is no longer listed as active and, if unpinned and idle, is evicted |
| `max_confirmation_delay` | duration, `<n>ms` or `<n>s` | `10ms` | reserved | Longest time a received message waits before it is confirmed |
| `packet_retransmission_timeout` | duration, `<n>ms` or `<n>s` | `200ms` | applied | Time after which an unconfirmed data packet is sent again; each further wait doubles, max_backoff_doublings times at most |
| `retransmission_retry_limit` | integer | `10` | applied | Retransmissions of a data packet before the message is reported as timed out (0: never retransmit) |
| `checksum` | text | `off` | applied | Datagram checksum: crc32c (CRC-32C of the header and the payload, computed and checked) or off (neither); both ends should agree |
| `block_size` | bytes, optional `K`/`M`/`G` suffix | `1024` | applied | Payload of a full datagram: 1K, 4K or 8K (the datagram is 20 bytes more; the MTU must be at least that plus 28: 1500 for 1K, 9000 for 4K and 8K; a datagram larger than the MTU is an error, never fragmented); a message larger than a block is sent as blocks; both ends must use the same value |
| `max_message_size` | bytes, optional `K`/`M`/`G` suffix | `0` | applied | Largest message accepted by send() and, announced by a sender, by the receiver; 0 is the most the block size allows, 8 * (block_size - 24) * block_size (7.8 MiB for 1K, 127.2 MiB for 4K, 510.5 MiB for 8K); a lower value is allowed |
| `max_enqueued_messages` | integer | `100000` | applied | Messages to one peer that are queued or sent and not yet confirmed; beyond it send() fails with queue_full |
| `max_enqueued_packets` | integer | `131072` | applied | Largest span between the last message sent to a peer and its watermark; further messages wait in the queue (bounds the state both ends keep) |
| `max_incomplete_messages` | integer | `1024` | applied | Messages being reassembled, all peers together; beyond it blocks of new messages are dropped unconfirmed and the sender retransmits |
| `max_reassembly_bytes` | bytes, optional `K`/`M`/`G` suffix | `0` | applied | Memory of the messages being reassembled (message sizes and bitmaps), all peers together; 0 is four times the largest message size in effect, otherwise at least max_message_size; beyond it blocks of new messages are dropped unconfirmed |
| `reassembly_timeout` | duration, `<n>ms` or `<n>s` | `30s` | applied | An incomplete message that received no new block for this long is dropped; it should exceed 2^max_backoff_doublings (64) times packet_retransmission_timeout |
| `max_pending_confirmations` | integer | `1000000` | applied | Confirmations one peer may leave unacknowledged (not passed by its watermark); more means the peer does not acknowledge and the instance stops with confirmations_overflow |
| `max_rx_queue` | integer | `100000` | applied | Received messages waiting for receive(), all peers together; beyond it data packets are dropped unconfirmed and the sender retransmits |
| `max_tracked_messages` | integer | `100000` | applied | Messages per peer whose state message_state() can report; older ones read as unknown |
| `max_pending_events` | integer | `100000` | applied | Events waiting for poll_events(); beyond it the oldest are dropped |
| `socket_receive_buffer` | bytes, optional `K`/`M`/`G` suffix | `16777216` | applied | Kernel receive buffer of the UDP socket in bytes; the kernel may accept less (Linux: net.core.rmem_max), which is warned at start and shown in the statistics (socket_receive_buffer) |
| `socket_send_buffer` | bytes, optional `K`/`M`/`G` suffix | `16777216` | applied | Kernel send buffer of the UDP socket in bytes; the kernel may accept less (Linux: net.core.wmem_max), which is warned at start and shown in the statistics (socket_send_buffer) |
| `receiver_cpu` | CPU number or `any` | `any` | applied | CPU the receiver thread is pinned to (any: not pinned); start() fails if the CPU is not allowed |
| `sender_cpu` | CPU number or `any` | `any` | applied | CPU the sender thread is pinned to (any: not pinned); start() fails if the CPU is not allowed |
| `latency_histograms` | `true` or `false` | `false` | applied | Time the messages: histograms of the time from send() to the first datagram and to the peer's confirmation, and from a message entering the receive queue to receive(), per peer and for the instance (statistics `latency`); about 16 KiB per peer; off: nothing is stamped or stored |
| `message_trace_capacity` | integer | `0` | applied | Records of the message trace ring (context::message_trace()): the last messages with their stamps, older ones overwritten and counted; 0: no trace, nothing allocated |
| `recovery_histograms` | `true` or `false` | `false` | applied | Measure recovery: distributions of the time between a datagram and its retransmission, of the retransmissions per message and per block, of the recovery time of a loss event and of the reorder distance, per peer and for the instance (statistics `recovery`); about 20 KiB per peer; off: nothing is tracked or stored |
| `receive_slots` | integer | `1024` | applied | Messages one recvmmsg() call takes at most, each one datagram: a slot is block_size + 20 bytes and 96 bytes of records, allocated once with the context (about 1.1 MiB at 1K blocks); with receive_coalescing a message is up to 65535 bytes of datagrams and so is a slot, and no more than 64 are used; 1 to 65536 |
| `send_slots` | integer | `1024` | applied | Datagrams the sender thread prepares in one round at most, of all peers together; each slot is block_size + 20 bytes and 208 bytes of records, allocated once with the context (about 1.2 MiB at the default with 1K blocks); with fewer than the busy peers need, those with later ids wait while the earlier ones have traffic; 1 to 65536 |
| `max_data_datagrams_per_peer` | integer | `32` | applied | Data datagrams (first transmissions, retransmissions, blocks) for one peer in one round of the sender thread; 1 to 65536 |
| `block_share_percent` | integer | `50` | applied | Share of a round's data datagrams for one peer that the blocks of larger messages keep while a queued message waits, in percent of max_data_datagrams_per_peer (one datagram at least): the rest of the round starts the queued messages first, so a small message is not sent after every block of a large one; 100: the blocks of the started messages go before the next queued message; 1 to 100 |
| `send_wait` | text | `gather_by_rate` | applied | How the sender thread waits after a round that found nothing: gather_by_rate pauses send_wait_pause before it waits when datagrams went faster than one per send_wait_interval since the last wait (at least send_wait_min_datagrams of them); no_gather never pauses; gather_after_short_wait pauses when the last wait ended within send_wait_interval; gather_after_round pauses when at least send_wait_min_datagrams went since the last wait; fixed_sleep sleeps send_wait_pause and takes no notification; the datagrams are the same with each |
| `send_wait_pause` | duration, `<n>us`, `<n>ms` or `<n>s` | `200us` | applied | The pause of the gathering send_wait policies, and the sleep of fixed_sleep: work that arrives meanwhile is sent in one round; 0 to 10ms |
| `send_wait_interval` | duration, `<n>us`, `<n>ms` or `<n>s` | `10us` | applied | gather_by_rate: the mean time per datagram below which the sender thread pauses; gather_after_short_wait: the length of a wait below which it pauses before the next one; 0 to 1s |
| `send_wait_min_datagrams` | integer | `2` | applied | Datagrams since the last wait below which gather_by_rate and gather_after_round do not pause; 1 to 65536 |
| `send_segmentation` | `true` or `false` | `true` | applied | Send equal datagrams to one peer as one message with UDP_SEGMENT (Linux), which the kernel cuts into the same datagrams again: fewer calls into the kernel per datagram, the same datagrams on the wire; true is used where the kernel takes it and is turned off for the instance at the first refusal; false sends one datagram per message |
| `send_segmentation_max_message` | bytes, optional `K`/`M`/`G` suffix | `4194304` | applied | Longest message whose datagrams send_segmentation joins: the blocks of a longer message are sent one by one, because nothing but the sender's speed paces so long a burst and a receiver that falls behind loses what its socket buffer cannot hold; 0 joins service datagrams only |
| `receive_coalescing` | `true` or `false` | `true` | applied | Ask the kernel to hand several datagrams of one sender over as one message (UDP_GRO), which the receiver thread cuts into the same datagrams again: fewer trips through the socket per datagram, the same datagrams handled; the receive slots are then at most 64 of 65535 bytes each (receive_slots can lower their number) in place of receive_slots of block_size + 20 bytes |
| `max_confirmation_datagrams_per_peer` | integer | `32` | applied | Datagrams of confirmation entries for one peer in one round of the sender thread; a datagram carries block_size / 8 - 2 one-word entries; 1 to 65536 |
| `max_closing_datagrams_per_peer` | integer | `4` | applied | Closing notices for one peer in one round of the sender thread; a notice names block_size / 8 - 1 refused ids; 1 to 65536 |
| `max_rx_held_datagrams` | integer | `100000` | applied | Received datagrams a packet filter (config::filter) holds back at once; one it delays beyond that is dropped and counted filter_rx_dropped; nothing is allocated in advance; 1 to 16777216 |
| `max_backoff_doublings` | integer | `6` | applied | Times a wait doubles at most: the k-th wait after a send of a data datagram (base packet_retransmission_timeout), of a confirmation or of a refused id (base peer_heartbeat_delay) is the base times 2^min(k, this); 0: every wait is the base; 0 to 16 |
