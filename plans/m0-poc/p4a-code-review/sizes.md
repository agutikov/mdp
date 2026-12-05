# P4a-S5: sizes

The sizes, counts, capacities and bounds of `include/mdp/` and `src/mdp/` (R-28, [O-112](../../owner-ledger.md)): which
become configuration keys, which stay constants and why. The inventory at the end is the output of
`python3 tools/check_sizes.py --list`, held to the sources and to the list of constants
(`tools/size_constants.txt`) by `tools/check_sizes.py --check`; `--write` rewrites it.

## What the inventory counts

An integral `constexpr` object, a `#define` of one integer, and every other integer literal except 0 and 1 (a literal
that is a time also when it is 1), comments and strings left out. A number in the default of a member of `struct
config` named like a key is that key's default and needs no entry. Not seen: a size written as 0 or 1 outside a
`constexpr` or a time, and a bound that is no number in the code (the sender's hold of datagrams a packet filter
delays has none, [O-141](../../owner-ledger.md)).

## Classes

| Class of the brief | Here |
| --- | --- |
| wire | `wire`; `algorithm` (CRC-32C, the checksum the format carries) |
| already a key | `key` (the default of a key), `default` (the rule of a derived default) |
| hardcoded tunable | the new keys below |
| time | `time` ([O-140](../../owner-ledger.md): listed, left) |
| not a size of a deployment | `unit`, `layout`, `system`, `stats`, `log`, `filter`, `test`, each line with its reason ([O-141](../../owner-ledger.md)); `range` (the ends of the new keys' ranges) |

The peer takes the keys through `--config` (`mdp_peer --help` lists them all); they have no flags of their own
([O-144](../../owner-ledger.md)).

**Existing keys** (`max_*`, `block_size`, the socket buffers, the retransmission and reassembly keys) are unchanged.
Two places repeated their defaults and stop doing so: the `params` of `sender_window` and `receiver_window` take
the defaults of `mdp::config` (the one that differed, `delivered_repeats` 10 against the key's 5, was seen only by
tests, which build windows without a configuration; the instance always sets it), and the budget a `receiver_window`
builds when it is given none follows the keys `max_reassembly_bytes` (four times the largest message) and
`max_incomplete_messages` instead of 64 MiB and 1024 of its own (only tests build such a window).

## New keys

Every key is a count, parsed like the other counts (`from_string`, `from_dict`, `--config` of `mdp_peer`), checked by
the constructor of the context, fixed for the life of the context. A value outside its range:
`std::invalid_argument("mdp::config::<key>: must be <low> to <high>")`. A text that is no number is refused at
parsing, as for the other keys: `config key 'send_slots' = 'many': expected a non-negative integer`.

<!-- check_sizes: keys begin -->

| Key | Default | Range | Replaces | Thread that uses it |
| --- | --- | --- | --- | --- |
| `receive_slots` | `1024` | 1 to 65536 | `receiver_state::slots` | receiver |
| `send_slots` | `1024` | 1 to 65536 | `sender_state::datagram_slots` | sender |
| `max_rx_held_datagrams` | `100000` | 1 to 16777216 | `receiver_state::max_held` | receiver |
| `max_data_datagrams_per_peer` | `32` | 1 to 65536 | `sender_state::data_datagrams_per_peer` | sender |
| `max_confirmation_datagrams_per_peer` | `32` | 1 to 65536 | `sender_state::entry_datagrams_per_peer` | sender |
| `max_closing_datagrams_per_peer` | `4` | 1 to 65536 | `sender_state::closing_datagrams_per_peer` | sender |
| `max_backoff_doublings` | `6` | 0 to 16 | `backoff_cap_exponent` | both (windows under the peer's mutex), and the constructor |

<!-- check_sizes: keys end -->

No key can change while the context runs: the slot arrays are one allocation each in the constructor and are never
resized, so no allocation moves to the data path. Below, $B$ is `block_size`, 20 the datagram header.

### `receive_slots`

Datagrams one `recvmmsg` call can take. Memory, per context, allocated in the constructor:

$$M_{rx} = N_{rx}\,(B + 20 + 96)$$

($B+20$ the datagram's slot; 96 its `mmsghdr`, source address and `iovec` on x86-64). The slot bytes are not written
until a datagram lands in them, so resident memory grows with the batches actually taken; a batch is no larger than
what the socket buffer holds.

| `receive_slots` | `block_size` | $M_{rx}$ |
| --- | --- | --- |
| 1 | 1K | 1140 bytes: one datagram per system call (slower, nothing else) |
| 64 | 1K | 72960 bytes |
| 1024 (default) | 1K | 1167360 bytes, 1.11 MiB |
| 65536 | 1K | 74711040 bytes, 71.25 MiB |
| 65536 | 8K | 544473088 bytes, 519.25 MiB |

Example: `receive_slots=65536` on a socket that holds 3000 datagrams: one call returns all 3000 (`recvmmsg` has no
limit of its own below the slot count). `receive_slots=0` or `65537`:
`mdp::config::receive_slots: must be 1 to 65536`.

### `send_slots`

Datagrams prepared in one round of the sender thread and handed to `sendmmsg`. Memory, per context, in the
constructor:

$$M_{tx} = N_{tx}\,(B + 20 + 208) + (B + 20)$$

(208: two `mmsghdr`, two `iovec`, two tags per slot; the last term is the one datagram the packet filter reads). The
kernel takes at most 1024 datagrams per `sendmmsg` call; a larger batch goes out in several calls.

| `send_slots` | `block_size` | $M_{tx}$ |
| --- | --- | --- |
| 1 | 1K | 2296 bytes |
| 1024 (default) | 1K | 1283092 bytes, 1.22 MiB |
| 65536 | 1K | 82052116 bytes, 78.25 MiB |
| 65536 | 8K | 551821332 bytes, 526.26 MiB |

A round serves the confirmations and heartbeats of every peer, then the data of every peer, each time in the order of
the peers' ids, until the slots are used up; the next round starts at the first peer again. Datagrams a packet filter
delayed take the slots a round left free. Example,
`send_slots=6`, `max_data_datagrams_per_peer=4`, two established peers A (the lower id) and B with 10 one-datagram
messages queued each, no service datagram due:

| Round | A sends ids | B sends ids |
| --- | --- | --- |
| 1 | 1-4 | 1-2 |
| 2 | 5-8 | 3-4 |
| 3 | 9-10 | 5-8 |
| 4 | | 9-10 |

With fewer slots than the busy peers need, the later ones get what the earlier ones leave in a round. That is how a
round works at the default too (32 peers with data fill 1024 slots); a small value brings it to few peers. No
rotation was added: [O-143](../../owner-ledger.md).
`send_slots=0`: `mdp::config::send_slots: must be 1 to 65536`.

### `max_rx_held_datagrams`

Received datagrams a packet filter (`config::filter`) holds back at once; a datagram it delays beyond that is dropped
and counted `filter_rx_dropped`, so the sender sends it again. Nothing is allocated in advance; the cost is at most

$$M_{held} \le N_{held}\,(L + c)$$

($L \le B + 20$ the datagram, $c$ one node of an ordered map with an address and a buffer).

Example: `max_rx_held_datagrams=2`, a filter that delays every received datagram by 100 ms, a batch of 5: 2 are held
(`filter_delayed` 2), 3 are dropped (`filter_rx_dropped` 3) and retransmitted by the sender; every message arrives.
`max_rx_held_datagrams=0`: `mdp::config::max_rx_held_datagrams: must be 1 to 16777216`.

### `max_data_datagrams_per_peer`

Data datagrams (first transmissions, retransmissions, blocks) for one peer in one round. No memory of its own: the
round's list of transmissions has at most $\min(\text{this}, N_{tx})$ entries.

Example: 100 messages of one datagram queued for one peer, `max_data_datagrams_per_peer=4`: 25 rounds of 4.
Default 32: 4 rounds. `0`: `mdp::config::max_data_datagrams_per_peer: must be 1 to 65536`.

### `max_confirmation_datagrams_per_peer`

Datagrams of confirmation entries for one peer in one round. A datagram carries $B/8 - 2$ one-word entries (126 at
1K). Example: 1000 entries due: 8 datagrams, one round at the default, 8 rounds at `1`.
`0`: `mdp::config::max_confirmation_datagrams_per_peer: must be 1 to 65536`.

### `max_closing_datagrams_per_peer`

Closing notices for one peer in one round. A notice names $B/8 - 1$ refused ids (127 at 1K). Example: 1000 refused
ids due: 2 rounds at the default 4, 8 rounds at `1`.
`0`: `mdp::config::max_closing_datagrams_per_peer: must be 1 to 65536`.

### `max_backoff_doublings`

The wait after the $k$-th send of a datagram, a confirmation entry or a refused id is
$t_0 \cdot 2^{\min(k, d)}$, $d$ = `max_backoff_doublings`; $t_0$ is `packet_retransmission_timeout` for data and
`peer_heartbeat_delay` for entries. No memory.

With the defaults of the retransmission keys (200 ms, 10 retransmissions), the time after which a message to a silent
peer is given up:

$$T = t_0 \Big( 2^{m} - 1 + (R + 1 - m)\, 2^{d} \Big), \quad m = \min(R + 1, d)$$

| $d$ | waits | $T$ |
| --- | --- | --- |
| 0 | 11 of 0.2 s | 2.2 s |
| 3 | 0.2, 0.4, 0.8, then 8 of 1.6 s | 14.2 s |
| 6 (default) | 0.2 to 6.4 s, then 5 of 12.8 s | 76.6 s |
| 16 | 0.2 s doubling to 204.8 s | 409.4 s |

What follows $d$: a configured `peer_heartbeat_delay` or `packet_retransmission_timeout` is held at a hundred years
$/ 2^d$ (`[context] packet_retransmission_timeout: 49275000000ms and longer count as never` at the default,
`48120117ms` at 16); the warning about a short reassembly timeout names the factor
(`[context] reassembly_timeout (1000ms) is below 8 times packet_retransmission_timeout (200ms): ...` at $d = 3$).
`17`: `mdp::config::max_backoff_doublings: must be 0 to 16`.

## Stays a constant

| What | Class | Why |
| --- | --- | --- |
| header, entry, id, incarnation, flag and offset constants of `wire.h`; the header size, block sizes and bitmap formula of `config.h` | wire | the datagram format |
| the polynomial, tables, shifts and word steps of `wire.cc` | algorithm | CRC-32C |
| `idle_sleep`, `eviction_period`, the receive timeout with a filter, the poll of `stop()`, the hundred years that count as never, the smallest reorder delay | time | R-28 says sizes; what a timer does is a P5 question ([O-140](../../owner-ledger.md)) |
| `warning_repeat_factor` (16) | log | thins two warnings; holds and sends nothing ([O-141](../../owner-ledger.md)) |
| `largest_socket_buffer` (2^30) | system | `setsockopt` takes an `int` and Linux doubles it; the socket buffer keys are the tunables |
| the histograms' eight sub-buckets per power of two | stats | `mdp::histogram` is a public type of fixed size; the statistics' documented resolution ([O-141](../../owner-ledger.md)) |
| the schema version | stats | not a size |
| `max_reorder_delay`, `max_duplicate_gap` | filter | members of `loss_filter_config`, set by the application |
| units, radix, tuple and iovec indexes, the duration table | unit, layout | not sizes |
| the numbers of the mutations | test | not in the default build |

## Tests

| What | Where |
| --- | --- |
| every default against the table above; each range's ends accepted, outside refused with the text; the text of a value that is no number | `tests/test_config.cc` (`sizes`), `tools/check_sizes.py --check` (page against `MDP_CONFIG_KEYS`) |
| what `recvmmsg` is given at 1, 64, 65536 slots; the table of rounds; the confirmation and closing datagrams of a round at 1, the default and 65536; the held filter datagrams | `tests/test_sizes.cc` (the examples above, computed) |
| the oracle under loss, duplication and reordering with each key at the smallest, a middle and the largest value, and all smallest, all largest | `tests/test_sizes.cc` (`same_answer_at_every_value`) |
| the hold of a message to a silent peer at 0, 3, 6 and 16 doublings | `tests/test_peer_record.cc` |
| the warnings that follow `max_backoff_doublings` | `tests/test_logging.cc` |
| the invariance scenario against the original build at the same values, also on sanitizer builds | `tools/invariance/run.py --sizes`, `--build build/asan` |
| verdicts of `mdp_peer` with all keys smallest and largest | `tests/peer/run_peer_tests.py` (`sizes`) |

The oracle and invariance runs refuse no message, so no closing notice is sent in them: at their values
`max_closing_datagrams_per_peer` is shown only to change nothing else; what it bounds is held by the round test of
`tests/test_sizes.cc`.

Small values are slow, not wrong: one slot is one datagram per `recvmmsg` or per round of the sender; without doublings
every wait is the base, so a silent peer is given up sooner (2.2 s at the defaults) and a lossy path sees more
retransmissions. A message can then be given up after fewer retransmissions than the retry limit when the rounds have
less room than is due: [F-071](../findings/F-071-retransmission-counted-before-sent.md), older than this stage.

## Machine code

Reading a bound from a member instead of a constant changes code near the hot path; S6 measures these (listed beside
S4's list in [review.md](review.md), "For S6").

## Inventory

<!-- check_sizes: inventory begin -->
| Class | File | Item | Reason |
| --- | --- | --- | --- |
| key | `include/mdp/config.h` | default of `peer_start_heartbeat_timeout` = `30s` | a configuration key |
| key | `include/mdp/config.h` | default of `peer_heartbeat_delay` = `100ms` | a configuration key |
| key | `include/mdp/config.h` | default of `peer_heartbeat_timeout` = `10s` | a configuration key |
| key | `include/mdp/config.h` | default of `max_confirmation_delay` = `10ms` | a configuration key |
| key | `include/mdp/config.h` | default of `packet_retransmission_timeout` = `200ms` | a configuration key |
| key | `include/mdp/config.h` | default of `retransmission_retry_limit` = `10` | a configuration key |
| key | `include/mdp/config.h` | default of `delivered_repeats` = `5` | a configuration key |
| key | `include/mdp/config.h` | default of `delivery_timeout` = `60s` | a configuration key |
| key | `include/mdp/config.h` | default of `max_enqueued_messages` = `100000` | a configuration key |
| key | `include/mdp/config.h` | default of `max_enqueued_packets` = `65536` | a configuration key |
| key | `include/mdp/config.h` | default of `max_pending_confirmations` = `1000000` | a configuration key |
| key | `include/mdp/config.h` | default of `max_rx_queue` = `100000` | a configuration key |
| key | `include/mdp/config.h` | default of `max_incomplete_messages` = `1024` | a configuration key |
| key | `include/mdp/config.h` | default of `reassembly_timeout` = `30s` | a configuration key |
| key | `include/mdp/config.h` | default of `max_tracked_messages` = `100000` | a configuration key |
| key | `include/mdp/config.h` | default of `max_pending_events` = `100000` | a configuration key |
| key | `include/mdp/config.h` | default of `socket_receive_buffer` = `16777216` | a configuration key |
| key | `include/mdp/config.h` | default of `socket_send_buffer` = `16777216` | a configuration key |
| key | `include/mdp/config.h` | default of `receive_slots` = `1024` | a configuration key |
| key | `include/mdp/config.h` | default of `send_slots` = `1024` | a configuration key |
| key | `include/mdp/config.h` | default of `max_data_datagrams_per_peer` = `32` | a configuration key |
| key | `include/mdp/config.h` | default of `max_confirmation_datagrams_per_peer` = `32` | a configuration key |
| key | `include/mdp/config.h` | default of `max_closing_datagrams_per_peer` = `4` | a configuration key |
| key | `include/mdp/config.h` | default of `max_rx_held_datagrams` = `100000` | a configuration key |
| key | `include/mdp/config.h` | default of `max_backoff_doublings` = `6` | a configuration key |
| wire | `include/mdp/config.h` | `const size_t datagram_header_size = 20` | the header of every datagram |
| wire | `include/mdp/config.h` | `const size_t block_size_small = 1024` | a value the key block_size may take (docs/protocol.md) |
| wire | `include/mdp/config.h` | `const size_t block_size_medium = 4096` | a value the key block_size may take (docs/protocol.md) |
| wire | `include/mdp/config.h` | `const size_t block_size_large = 8192` | a value the key block_size may take (docs/protocol.md) |
| wire | `include/mdp/config.h` | `const size_t ip_udp_header_size = 28` | the IPv4 header without options and the UDP header |
| wire | `include/mdp/config.h` | `literal 8 in max_blocks_for x1` | bits per byte: a block bitmap has one bit per block |
| wire | `include/mdp/config.h` | `literal 24 in max_blocks_for x1` | the watermark, incarnation and entry id words in front of a bitmap |
| default | `include/mdp/config.h` | `literal 4 in config::reassembly_limit x1` | max_reassembly_bytes = 0 is four times the largest message |
| filter | `include/mdp/filter.h` | `literal 5000 (time) in loss_filter_config x1` | default of loss_filter_config::max_reorder_delay |
| filter | `include/mdp/filter.h` | `literal 2000 (time) in loss_filter_config x1` | default of loss_filter_config::max_duplicate_gap |
| stats | `include/mdp/histogram.h` | `const size_t histogram_layout::sub_bucket_bits = 3` | eight sub-buckets per power of two: the resolution of every percentile, a public type of fixed size |
| stats | `include/mdp/histogram.h` | `const size_t histogram_layout::buckets = (size_t{1} << sub_bucket_bits) * std::numeric_limits<uint64_t>::digits` | follows from the sub-buckets |
| stats | `include/mdp/histogram.h` | `const size_t histogram_layout::index::per_power = size_t{1} << sub_bucket_bits` | follows from the sub-buckets |
| stats | `include/mdp/histogram.h` | `const size_t histogram_layout::upper_bound::per_power = size_t{1} << sub_bucket_bits` | follows from the sub-buckets |
| stats | `include/mdp/stats.h` | `const #define MDP_STATS_SCHEMA_VERSION = 12` | the version of the statistics schema |
| layout | `src/mdp/sender.h` | `literal 2 in the file x1` | a datagram is two iovecs: header and payload |
| time | `src/mdp/sender.h` | `const std::chrono::milliseconds sender_state::idle_sleep {1}` | the wait of a sender round with nothing to send |
| time | `src/mdp/sender.h` | `const std::chrono::milliseconds sender_state::eviction_period {100}` | between two looks for idle peers |
| layout | `src/mdp/sender.h` | `literal 2 in sender_state::sender_state x1` | a datagram is two iovecs |
| wire | `src/mdp/wire.h` | `const size_t wire::header_size = datagram_header_size` | the header of every datagram |
| wire | `src/mdp/wire.h` | `const size_t wire::word_bytes = 8` | a word of a payload |
| wire | `src/mdp/wire.h` | `const unsigned wire::bits_per_byte = 8` | bits per byte |
| wire | `src/mdp/wire.h` | `const size_t wire::bits_per_word = word_bytes * bits_per_byte` | bits of a word |
| wire | `src/mdp/wire.h` | `const unsigned wire::id_bits = 56` | the id part of a word |
| wire | `src/mdp/wire.h` | `const size_t wire::offset_flags_and_id = 0` | header layout |
| wire | `src/mdp/wire.h` | `const size_t wire::offset_size = 8` | header layout |
| wire | `src/mdp/wire.h` | `const size_t wire::offset_block = 12` | header layout |
| wire | `src/mdp/wire.h` | `const size_t wire::offset_checksum = 16` | header layout |
| wire | `src/mdp/wire.h` | `const uint8_t wire::flag_service = 0x80` | header flag |
| wire | `src/mdp/wire.h` | `const uint8_t wire::flag_multipart = 0x20` | header flag |
| wire | `src/mdp/wire.h` | `const uint8_t wire::flag_service_type_mask = 0x0F` | the type bits of a service datagram |
| wire | `src/mdp/wire.h` | `const uint8_t wire::service_confirmation = 0x01` | service type |
| wire | `src/mdp/wire.h` | `const uint8_t wire::service_closing = 0x02` | service type |
| wire | `src/mdp/wire.h` | `const uint8_t wire::entry_received = 0x40` | entry type |
| wire | `src/mdp/wire.h` | `const uint8_t wire::entry_delivered = 0x08` | entry type |
| wire | `src/mdp/wire.h` | `const uint8_t wire::entry_blocks = 0x20` | entry type |
| wire | `src/mdp/wire.h` | `const uint8_t wire::entry_refused = 0x04` | entry type |
| wire | `src/mdp/wire.h` | `const uint64_t wire::id_mask = (1ULL << id_bits) - 1` | the id part of a word |
| wire | `src/mdp/wire.h` | `const uint64_t wire::incarnation_mask = id_mask` | the incarnation word |
| wire | `src/mdp/wire.h` | `const unsigned wire::incarnation_pid_bits = 14` | incarnation layout |
| wire | `src/mdp/wire.h` | `const uint64_t wire::id_limit = 1ULL << 53U` | the largest message id |
| wire | `src/mdp/wire.h` | `literal 4 in wire x2` | a 32-bit field of the header |
| wire | `src/mdp/wire.h` | `const size_t wire::closing_prefix_bytes = word_bytes` | layout of a closing notice |
| wire | `src/mdp/wire.h` | `const size_t wire::confirmation_prefix_words = 2` | layout of a confirmation |
| wire | `src/mdp/wire.h` | `const size_t wire::confirmation_prefix_bytes = word_bytes * confirmation_prefix_words` | layout of a confirmation |
| unit | `src/mdp/config.cc` | `const int64_t ms_per_s = 1000` | milliseconds per second |
| unit | `src/mdp/config.cc` | `literal 10 in parse_number x1` | radix |
| unit | `src/mdp/config.cc` | `literal 10U in parse_size x1` | the suffix K: 2^10 |
| unit | `src/mdp/config.cc` | `literal 20U in parse_size x1` | the suffix M: 2^20 |
| unit | `src/mdp/config.cc` | `literal 30U in parse_size x1` | the suffix G: 2^30 |
| time | `src/mdp/context.cc` | `const std::chrono::milliseconds longest_wait = std::chrono::hours(24 * 365 * 100)` | a longer configured duration counts as never |
| layout | `src/mdp/context.cc` | `const std::array<duration_key, 5> duration_keys = (long), numbers 5` | the table of the duration keys, one row each |
| range | `src/mdp/context.cc` | `const size_t most_slots = 65536` | the most datagram slots of a thread |
| range | `src/mdp/context.cc` | `const size_t most_datagrams_per_peer = 65536` | the most datagrams of one kind for one peer in one round |
| range | `src/mdp/context.cc` | `const size_t most_held_datagrams = size_t{1} << 24U` | the most received datagrams a packet filter holds back |
| range | `src/mdp/context.cc` | `const uint32_t most_backoff_doublings = 16` | the upper end of max_backoff_doublings |
| range | `src/mdp/context.cc` | `const std::array ranged_keys = (long), numbers 1 1 1 1 1 1` | the table of the ranged keys and their lower ends |
| system | `src/mdp/context.cc` | `const size_t largest_socket_buffer = size_t{1} << 30U` | setsockopt() takes an int and Linux doubles it |
| time | `src/mdp/context.cc` | `const suseconds_t filtered_receive_timeout_us = 1000` | the receive timeout of a socket with a packet filter |
| test | `src/mdp/context.cc` | `literal 4096 in deliver x1` | the least a leaked buffer of the mutation leak_buffer has |
| test | `src/mdp/context.cc` | `literal 0xA5 in deliver x1` | the filler of the mutation leak_buffer |
| test | `src/mdp/context.cc` | `literal 100 in publish_events x1` | the mutation stall_drain keeps back every 100th confirmation |
| unit | `src/mdp/context.cc` | `literal 1024 in start x2` | bytes per KiB, in a log line |
| time | `src/mdp/context.cc` | `literal 1 (time) in stop x1` | the poll of the network part of stop() |
| unit | `src/mdp/filter.cc` | `literal 2 in loss_filter x3` | two random streams per seed, one per direction |
| time | `src/mdp/filter.cc` | `literal 1 (time) in draw_faults x1` | the smallest delay of a reordered datagram (mdp/filter.h) |
| unit | `src/mdp/peer.cc` | `const auto hold_limit_of::most = (long), numbers 2` | half the range of a time point: where a sum of waits saturates |
| log | `src/mdp/receiver.cc` | `const uint64_t warning_repeat_factor = 16` | a repeated warning is logged at the 1st, 16th, 256th ... time |
| layout | `src/mdp/receiver_window.cc` | `literal 2 in poll x1` | the third member of a tuple |
| layout | `src/mdp/sender.cc` | `literal 2 in sender_build_batch x1` | a datagram is two iovecs |
| wire | `src/mdp/wire.cc` | `literal 4 in wire x2` | a 32-bit field of the header |
| wire | `src/mdp/wire.cc` | `literal 4 in wire::get_u32 x1` | bytes of a 32-bit field |
| wire | `src/mdp/wire.cc` | `literal 4 in wire::put_u32 x1` | bytes of a 32-bit field |
| wire | `src/mdp/wire.cc` | `literal 3 in wire::put_u32 x1` | the last byte of a 32-bit field |
| wire | `src/mdp/wire.cc` | `literal 4 in wire::encode_header x3` | the 32-bit fields of the header |
| wire | `src/mdp/wire.cc` | `literal 4 in wire::decode_header x3` | the 32-bit fields of the header |
| algorithm | `src/mdp/wire.cc` | `const uint32_t wire::crc32c_poly = 0x82F63B78U` | the reflected polynomial |
| algorithm | `src/mdp/wire.cc` | `const uint32_t wire::crc32c_start = 0xFFFFFFFFU` | the start value |
| algorithm | `src/mdp/wire.cc` | `literal 256 in wire x1` | table entries: one per byte value |
| algorithm | `src/mdp/wire.cc` | `literal 8 in wire x1` | slicing by eight: tables |
| algorithm | `src/mdp/wire.cc` | `const crc_tables wire::tables::t = (lambda)` | the tables, computed at compile time |
| algorithm | `src/mdp/wire.cc` | `literal 256 in wire::tables x2` | byte values |
| algorithm | `src/mdp/wire.cc` | `literal 8 in wire::tables x2` | bits of a byte, tables |
| algorithm | `src/mdp/wire.cc` | `literal 8U in wire::tables x1` | shift by a byte |
| algorithm | `src/mdp/wire.cc` | `literal 0xFFU in wire::tables x1` | byte mask |
| algorithm | `src/mdp/wire.cc` | `literal 8 in wire::update_software x4` | eight bytes a step |
| algorithm | `src/mdp/wire.cc` | `literal 7 in wire::update_software x1` | table index |
| algorithm | `src/mdp/wire.cc` | `literal 0xFFU in wire::update_software x8` | byte mask |
| algorithm | `src/mdp/wire.cc` | `literal 6 in wire::update_software x1` | table index |
| algorithm | `src/mdp/wire.cc` | `literal 8U in wire::update_software x2` | shift by a byte |
| algorithm | `src/mdp/wire.cc` | `literal 5 in wire::update_software x1` | table index |
| algorithm | `src/mdp/wire.cc` | `literal 16U in wire::update_software x1` | shift |
| algorithm | `src/mdp/wire.cc` | `literal 4 in wire::update_software x1` | table index |
| algorithm | `src/mdp/wire.cc` | `literal 24U in wire::update_software x1` | shift |
| algorithm | `src/mdp/wire.cc` | `literal 3 in wire::update_software x1` | table index |
| algorithm | `src/mdp/wire.cc` | `literal 32U in wire::update_software x1` | shift |
| algorithm | `src/mdp/wire.cc` | `literal 2 in wire::update_software x1` | table index |
| algorithm | `src/mdp/wire.cc` | `literal 40U in wire::update_software x1` | shift |
| algorithm | `src/mdp/wire.cc` | `literal 48U in wire::update_software x1` | shift |
| algorithm | `src/mdp/wire.cc` | `literal 56U in wire::update_software x1` | shift |
| layout | `src/mdp/wire.cc` | `const #define MDP_CRC32C_X86 = 1` | a flag: which implementation is compiled |
| algorithm | `src/mdp/wire.cc` | `literal 8 in wire::update_x86 x4` | the 8-byte instruction |
| algorithm | `src/mdp/wire.cc` | `literal 4 in wire::update_x86 x4` | the 4-byte instruction |
| algorithm | `src/mdp/wire.cc` | `literal 2 in wire::update_x86 x4` | the 2-byte instruction |
| layout | `src/mdp/wire.cc` | `const #define MDP_CRC32C_ARM = 1` | a flag: which implementation is compiled |
| algorithm | `src/mdp/wire.cc` | `literal 8 in wire::update_arm x4` | the 8-byte instruction |
| wire | `src/mdp/wire.cc` | `literal 4 in wire::seal x1` | the checksum field |
<!-- check_sizes: inventory end -->
