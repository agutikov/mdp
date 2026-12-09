#pragma once

/*
 * MDP configuration of one instance (see mdp/context.h).
 */

#include "asio/ip/udp.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>

#include <spdlog/common.h>
#include <spdlog/logger.h>

namespace mdp {

// Only IPv4 is supported: a listen or peer address must be an IPv4 address.
using endpoint = asio::ip::udp::endpoint;

// Identifies a peer within one context. Assigned in order of creation, starting
// at 0, never reused; the same number appears in the statistics.
using peer_id = uint64_t;

// Identifies a message sent to one peer. The ids to one peer are 1, 2, 3, ... in
// the order of send(); 0 is never a message id.
using msg_id = uint64_t;

std::string to_string(const endpoint& ep);

// Resolves host and service (port) to the first matching UDP endpoint.
// Throws std::system_error when resolution fails.
endpoint resolve(const std::string& host, const std::string& service);

// Why an instance stopped working by itself.
// NOLINTNEXTLINE(performance-enum-size): the type of the enum is part of the interface
enum class error_code
{
    receive_failed,         // recvmmsg() failed with an unrecoverable errno
    send_failed,            // sendmmsg() failed with an unrecoverable errno
    confirmations_overflow, // more than config::max_pending_confirmations unacknowledged confirmations for one peer
    id_space_exhausted,     // message ids to one peer passed 2^53
    datagram_exceeds_mtu,   // thrown, not reported later (see mtu_error): the largest datagram does not fit an MTU
};

struct error
{
    // cppcheck-suppress uninitMemberVarNoCtor ; an error is made with its code given
    error_code code;
    int sys_errno = 0; // errno of the failed call, 0 if none
    std::string message;
};

// True when the library was built with -Dmdp_trace=true: only then are the
// per-packet `trace` lines compiled in. Without it `trace` behaves as `debug`.
bool trace_compiled();

// Parses a log level: "off", "error", "warn", "info", "debug", "trace" and the
// other spellings of spdlog ("warning", "err", "critical"). Throws
// std::invalid_argument for anything else.
spdlog::level::level_enum parse_log_level(const std::string& name);

// Logging goes through spdlog. Each instance writes to its own spdlog logger,
// named by the local address and port of the instance (for example
// "127.0.0.1:5000"); it is not registered with spdlog and the spdlog default
// logger is never touched. The instance logger is a clone of `logger`: it
// shares the sinks, flush policy and error handler of `logger`, and has its own
// name and the level below. When `logger` is null the sink is a colored stderr
// sink. Sinks are shared between instances freely; spdlog's multi-threaded
// sinks serialize the calls. Every message starts with its component in
// brackets, e.g. "[context] starting the engine thread".
struct log_config
{
    spdlog::level::level_enum level = spdlog::level::info;
    std::shared_ptr<spdlog::logger> logger;
};

// Where the library learns an MTU (config::mtu_source): `remote` empty asks for the MTU of the interface the context
// is bound to (`local` is its address), otherwise for the MTU of the route from this host to
// `remote`. Returns the MTU in bytes, or nothing when it is not known (the datagram is then sent
// and the kernel, which never fragments, refuses one that does not fit). The default (an empty
// config::mtu_source) asks the system: the interface by its address, the route through a
// connected UDP socket. A replacement is for tests and simulations; it is called from the
// constructor of the context, from connect() and from the engine thread (the first datagram
// of an unknown peer, a datagram the kernel refused), and must not call into the context.
using mtu_lookup = std::function<std::optional<size_t>(const endpoint& local, const std::optional<endpoint>& remote)>;

// Whether datagrams carry a checksum: `crc32c` computes a CRC-32C of the header
// (without the checksum field) and the payload on send and checks it on receive
// (a datagram that fails is dropped and counted); `off` (the default) writes no
// checksum and checks none. Both ends of a link should use the same value: a
// receiver that checks drops the datagrams of a sender that does not compute.
// NOLINTNEXTLINE(performance-enum-size): the type of the enum is part of the interface
enum class checksum_mode
{
    off,
    crc32c,
};

// Thrown by the constructor of a context when the largest datagram does not fit the MTU of
// the interface it is bound to, and by context::connect() when it does not fit the MTU of
// the route to the peer (see "Datagram size and the MTU" in mdp/context.h).
// `code` is error_code::datagram_exceeds_mtu; what() names both sizes.
struct mtu_error : std::runtime_error
{
    mtu_error(const std::string& what, size_t path_mtu, size_t datagram) :
        std::runtime_error(what), mtu(path_mtu), datagram_on_wire(datagram)
    {
    }

    error_code code = error_code::datagram_exceeds_mtu;
    size_t mtu;              // the MTU found, bytes
    size_t datagram_on_wire; // the largest datagram, IPv4 and UDP headers included, bytes
};

// Thrown by context::connect() when the instance has config::max_peers peers already, or the memory of one more is not
// free (an evicted peer's memory comes back when nothing refers to it any more). A datagram from an address that has no
// peer is dropped instead, and counted (statistics peers_refused_limit).
struct peer_limit_error : std::runtime_error
{
    peer_limit_error(const std::string& what, size_t limit) : std::runtime_error(what), max_peers(limit) {}

    size_t max_peers; // config::max_peers
};

// Size of the header every datagram starts with (see docs/protocol.md).
inline constexpr size_t datagram_header_size = 20;

// Block sizes: the payload of every full datagram. A datagram is
// datagram_header_size + block_size bytes; a confirmation fits the same size.
inline constexpr size_t block_size_small = 1024;  // MTU 1500
inline constexpr size_t block_size_medium = 4096; // MTU 9000
inline constexpr size_t block_size_large = 8192;  // MTU 9000

constexpr bool valid_block_size(size_t block)
{
    return block == block_size_small || block == block_size_medium || block == block_size_large;
}

// Datagrams are never fragmented by IP. The largest datagram of an instance is
// datagram_header_size + block_size bytes of UDP payload; on the wire it also carries the
// 20-byte IPv4 header (no options) and the 8-byte UDP header. A link whose MTU is smaller than
// that cannot carry the instance's blocks: 1072, 4144 and 8240 bytes for the three block sizes.
inline constexpr size_t ip_udp_header_size = 28;

constexpr size_t max_datagram_on_wire(size_t block)
{
    return ip_udp_header_size + datagram_header_size + block;
}

// True when a datagram of the largest size for `block` fits a path of `mtu` bytes.
constexpr bool datagram_fits_mtu(size_t mtu, size_t block)
{
    return mtu >= max_datagram_on_wire(block);
}

// The largest message a block size carries: the whole block bitmap of an
// incomplete message is one confirmation entry that fits one datagram, so a
// message has at most 8 * (block - 24) blocks (24 = the watermark word, the
// incarnation word and the entry's id word).
constexpr size_t max_blocks_for(size_t block)
{
    return 8 * (block - 24); // NOLINT(cppcoreguidelines-avoid-magic-numbers): the formula of the comment above
}
constexpr size_t max_message_size_for(size_t block)
{
    return max_blocks_for(block) * block;
}

// What the engine, and a receive() or poll_events() with a timeout, do with nothing to do (config::engine_idle).
// NOLINTNEXTLINE(performance-enum-size): the type of the enum is part of the interface
enum class engine_idle_policy
{
    spin_then_sleep, // spin for engine_spin, then sleep
    sleep,           // sleep at once
    spin,            // never sleep
};

// Whether the engine holds data back after it has sent what there was (config::send_wait). While it holds back, for
// send_wait_pause, the messages queued meanwhile collect and then go out in one call; a peer with a whole round of
// datagrams waiting is not held back, and nothing else is delayed. The datagrams are the same with each.
// NOLINTNEXTLINE(performance-enum-size): the type of the enum is part of the interface
enum class send_wait_policy
{
    gather_by_rate,          // hold back when datagrams went faster than one per send_wait_interval
    no_gather,               // never hold back
    gather_after_short_wait, // hold back when the engine last had nothing to do for less than send_wait_interval
    gather_after_round,      // hold back when any send_wait_min_datagrams went
    fixed_sleep,             // never hold back; with nothing to do sleep send_wait_pause and take no notification
};

// When the engine reads the clock for the datagrams it handles (config::receive_clock).
// NOLINTNEXTLINE(performance-enum-size): the type of the enum is part of the interface
enum class receive_clock_source
{
    datagram, // as each datagram is handled
    call,     // once for all datagrams one receive call returned
};

// What a packet filter does with one datagram.
struct filter_verdict
{
    bool drop = false;
    // Flip this bit of the datagram, counted from the first bit of its first
    // byte (bit i is bit i % 8 of byte i / 8); negative: none, beyond the
    // datagram: none. The flip is made in a copy (the message the library keeps
    // for retransmission is not changed) after the checksum was computed, so
    // with `checksum=crc32c` the receiver drops the datagram and with
    // `checksum=off` it delivers the changed bytes.
    int64_t corrupt_bit = -1;
    bool duplicate = false;
    std::chrono::microseconds delay{ 0 };
    std::chrono::microseconds duplicate_delay{ 0 }; // delay of the second copy
};

// NOLINTNEXTLINE(performance-enum-size): the type of the enum is part of the interface
enum class filter_direction
{
    tx,
    rx,
};

// Optional hook to drop, duplicate, delay (and so reorder) datagrams on the way
// out (`tx`: after the library prepared the datagram, before the kernel gets it)
// and in (`rx`: after the kernel returned it, before the library looks at it),
// for loss tests without privileges. `datagram` is the whole datagram, header
// included. The hook is called from the engine thread, for both directions, and
// must not call into the context. A delayed datagram is released at the first
// turn of the engine after its time (the resolution is about a millisecond). mdp/filter.h
// has a seeded implementation.
using packet_filter = std::function<filter_verdict(filter_direction, const endpoint&, std::span<const std::byte> datagram)>;

// clang-format off

// NOLINTBEGIN(cppcoreguidelines-macro-usage): the key table is the one definition that the library and the generator of
// docs/config-keys.md read
// The keys of the string/dictionary form of the configuration (see
// config::from_string): X(name, kind, default, status, description).
//   kind:   endpoint ("ip:port", IPv4), duration ("<n>ms" or "<n>s"), short_duration (also "<n>us"), size
//           (bytes, optional K/M/G suffix of powers of 1024 on input), count,
//           level (spdlog level name), cpu (a CPU number or "any"), flag (true or false), text
//   status: applied  - the value changes what the library does
//           reserved - accepted and stored, not used yet
// docs/config-keys.md is generated from this list.
#define MDP_CONFIG_KEYS(X) \
    X(listen, endpoint, "0.0.0.0:0", applied, "Local IPv4 address and port to bind; port 0 lets the system choose") \
    X(log_level, level, "info", applied, "Log level: off, error, warn, info, debug, trace (also critical); trace lines exist only in a library built with mdp_trace=true") \
    X(peer_start_heartbeat_timeout, duration, "30s", reserved, "How long a newly connected peer may stay silent before it is considered lost") \
    X(peer_heartbeat_delay, duration, "100ms", applied, "Interval between service packets to a peer and base of the confirmation retransmission back-off") \
    X(peer_heartbeat_timeout, duration, "10s", applied, "How long a peer may stay silent before it is no longer listed as active and, if unpinned and idle, is evicted") \
    X(confirmation_repeat_delay, duration, "0s", applied, "Base of the back-off with which a confirmation entry is repeated until the sender's watermark has passed it: the first repeat comes twice this after the entry was sent, each further wait doubles, max_backoff_doublings times at most; 0 takes peer_heartbeat_delay. A confirmation that is lost is also sent again when the sender, not having it, sends the data again") \
    X(max_confirmation_delay, duration, "10ms", reserved, "Longest time a received message waits before it is confirmed") \
    X(packet_retransmission_timeout, duration, "200ms", applied, "Time after which an unconfirmed data packet is sent again; each further wait doubles, max_backoff_doublings times at most") \
    X(retransmission_retry_limit, count, "10", applied, "Retransmissions of a data packet before the message is reported as timed out (0: never retransmit)") \
    X(checksum, text, "off", applied, "Datagram checksum: crc32c (CRC-32C of the header and the payload, computed and checked) or off (neither); both ends should agree") \
    X(block_size, size, "1024", applied, "Payload of a full datagram: 1K, 4K or 8K (the datagram is 20 bytes more; the MTU must be at least that plus 28: 1500 for 1K, 9000 for 4K and 8K; a datagram larger than the MTU is an error, never fragmented); a message larger than a block is sent as blocks; both ends must use the same value") \
    X(max_message_size, size, "0", applied, "Largest message accepted by send() and, announced by a sender, by the receiver; 0 is the most the block size allows, 8 * (block_size - 24) * block_size (7.8 MiB for 1K, 127.2 MiB for 4K, 510.5 MiB for 8K); a lower value is allowed") \
    X(max_enqueued_messages, count, "8192", applied, "Messages to one peer that are queued or sent and not yet confirmed; beyond it send() fails with queue_full. Those of one datagram wait in a slot each, of block_size + 64 bytes, taken from the pool of the instance's message slots (memory_limit); when the pool has none left for the peer, send() fails with queue_full too") \
    X(max_enqueued_packets, count, "131072", applied, "Largest span between the last message sent to a peer and its watermark; further messages wait in the queue. At most: the span in effect is the largest power of two that memory_limit allows each of max_peers peers (statistics memory.span), and a datagram beyond a receiver's span is dropped unconfirmed") \
    X(max_incomplete_messages, count, "1024", applied, "Messages being reassembled, all peers together; beyond it blocks of new messages are dropped unconfirmed and the sender retransmits") \
    X(max_reassembly_bytes, size, "0", applied, "Memory of the messages being reassembled (message sizes and bitmaps), all peers together; 0 is four times the largest message size in effect, otherwise at least max_message_size; beyond it blocks of new messages are dropped unconfirmed") \
    X(reassembly_timeout, duration, "30s", applied, "An incomplete message that received no new block for this long is dropped; it should exceed 2^max_backoff_doublings (64) times packet_retransmission_timeout") \
    X(max_pending_confirmations, count, "1000000", applied, "Confirmations one peer may leave unacknowledged (not passed by its watermark); more means the peer does not acknowledge and the instance stops with confirmations_overflow") \
    X(max_rx_queue, count, "16384", applied, "Received messages waiting for receive(), all peers together; beyond it data packets are dropped unconfirmed and the sender retransmits. The memory for those of one datagram is a block of the delivery memory, taken when the instance is made") \
    X(max_tracked_messages, count, "100000", applied, "Messages per peer whose state message_state() can report; older ones read as unknown") \
    X(max_pending_events, count, "100000", applied, "Events waiting for poll_events(); beyond it the oldest are dropped") \
    X(memory_limit, size, "1073741824", applied, "The memory of the instance, all of it taken and written when it is made (1G: 1073741824): queues, windows, message slots, blocks of received messages, larger messages and their reassembly, and the datagram slots. What the keys state (max_peers, max_enqueued_messages, max_rx_queue, ...) is the most each can be; the limit divides what is left among them (docs/memory.md). A limit that cannot hold the keys' smallest form (one peer's windows, one message) is an error naming both sizes. The kernel's socket buffers and the buffers receive() hands to the application are not counted") \
    X(max_peers, count, "64", applied, "Peers the instance has at once, connected, pinned or met; a datagram from a further address is dropped and counted (peers_refused_limit) and connect() throws peer_limit_error, until an idle peer is evicted. Each peer has its share of memory_limit made at start: its windows, queues and tracked states") \
    X(socket_receive_buffer, size, "16777216", applied, "Kernel receive buffer of the UDP socket in bytes; the kernel may accept less (Linux: net.core.rmem_max), which is warned at start and shown in the statistics (socket_receive_buffer)") \
    X(socket_send_buffer, size, "16777216", applied, "Kernel send buffer of the UDP socket in bytes; the kernel may accept less (Linux: net.core.wmem_max), which is warned at start and shown in the statistics (socket_send_buffer)") \
    X(engine_cpu, cpu, "any", applied, "CPU the engine thread is pinned to (any: not pinned); start() fails if the CPU is not allowed") \
    X(engine_idle, text, "spin_then_sleep", applied, "What the engine does with nothing to do: spin_then_sleep spins for engine_spin after the last datagram or published work, then sleeps until a datagram, a wake-up or the next timer (at most 1 ms); sleep sleeps at once; spin never sleeps and holds a CPU. receive() and poll_events() called with a timeout wait the same way") \
    X(engine_spin, short_duration, "50us", applied, "How long engine_idle=spin_then_sleep spins before it sleeps, in the engine and in a waiting receive() or poll_events(); 0 to 10ms") \
    X(latency_histograms, flag, "false", applied, "Time the messages: histograms of the time from send() to the first datagram and to the peer's confirmation, and from a message entering the receive queue to receive(), per peer and for the instance (statistics `latency`); about 16 KiB per peer; off: nothing is stamped or stored") \
    X(message_trace_capacity, count, "0", applied, "Records of the message trace ring (context::message_trace()): the last messages with their stamps, older ones overwritten and counted; 0: no trace, nothing allocated") \
    X(recovery_histograms, flag, "false", applied, "Measure recovery: distributions of the time between a datagram and its retransmission, of the retransmissions per message and per block, of the recovery time of a loss event and of the reorder distance, per peer and for the instance (statistics `recovery`); about 20 KiB per peer; off: nothing is tracked or stored") \
    X(receive_slots, count, "1024", applied, "Messages one recvmmsg() call takes at most, each one datagram: a slot is block_size + 20 bytes and 96 bytes of records, allocated once with the context (about 1.1 MiB at 1K blocks); with receive_coalescing a message is up to 65535 bytes of datagrams and so is a slot, and no more than 64 are used; 1 to 65536") \
    X(send_slots, count, "2048", applied, "Datagrams the engine prepares in one round at most, of all peers together; each slot is block_size + 20 bytes and 208 bytes of records, allocated once with the context (about 1.2 MiB at the default with 1K blocks); with fewer than the busy peers need, those with later ids wait while the earlier ones have traffic; 1 to 65536") \
    X(max_data_datagrams_per_peer, count, "62", applied, "Data datagrams (first transmissions, retransmissions, blocks) for one peer in one round of sends; 1 to 65536") \
    X(block_share_percent, count, "50", applied, "Share of a round's data datagrams for one peer that the blocks of larger messages keep while a queued message waits, in percent of max_data_datagrams_per_peer (one datagram at least): the rest of the round starts the queued messages first, so a small message is not sent after every block of a large one; 100: the blocks of the started messages go before the next queued message; 1 to 100") \
    X(receive_clock, text, "call", applied, "When the engine reads the clock for what it stamps while handling datagrams (when a peer was last heard, when a confirmation is due, progress of a reassembly, the end of a sent message): datagram reads it as each datagram is handled, call once for all datagrams one receive call returned, so those stamps are as coarse as the handling of one call") \
    X(peer_traffic_counters, flag, "true", applied, "Count datagrams and bytes for each peer as well as for the instance; false: the counters of datagrams, bytes, blocks and retransmissions of a peer (statistics peers[].counters) stay 0, those of the instance and the counts of messages and their outcomes are kept as before") \
    X(send_wait, text, "gather_by_rate", applied, "When the engine holds data back after it has sent what there was, so that messages queued meanwhile go out in one call: gather_by_rate holds back for send_wait_pause when datagrams went faster than one per send_wait_interval since it last asked (at least send_wait_min_datagrams of them); no_gather never; gather_after_short_wait when the engine last had nothing to do for less than send_wait_interval; gather_after_round when at least send_wait_min_datagrams went; fixed_sleep never holds back, and with nothing to do sleeps send_wait_pause and takes no notification. A peer with a whole round of datagrams waiting is not held back; the datagrams are the same with each") \
    X(send_wait_pause, short_duration, "200us", applied, "The pause of the gathering send_wait policies, and the sleep of fixed_sleep: work that arrives meanwhile is sent in one round; 0 to 10ms") \
    X(send_wait_interval, short_duration, "10us", applied, "gather_by_rate: the mean time per datagram below which the engine holds data back; gather_after_short_wait: the length of an idle time below which it does; 0 to 1s") \
    X(send_wait_min_datagrams, count, "2", applied, "Datagrams since the last wait below which gather_by_rate and gather_after_round do not pause; 1 to 65536") \
    X(send_from_payload, flag, "false", applied, "Hand the kernel a block's payload from the message's own buffer instead of a copy in the datagram slot: one copy less per block sent (a message of one datagram is always sent from its slot); the message's buffer is kept until the datagrams that point into it have been given to the kernel; the datagrams are the same") \
    X(send_segmentation, flag, "true", applied, "Send equal datagrams to one peer as one message with UDP_SEGMENT (Linux), which the kernel cuts into the same datagrams again: fewer calls into the kernel per datagram, the same datagrams on the wire; true is used where the kernel takes it and is turned off for the instance at the first refusal; false sends one datagram per message") \
    X(send_segmentation_max_message, size, "4194304", applied, "Longest message whose datagrams send_segmentation joins: the blocks of a longer message are sent one by one, because nothing but the sender's speed paces so long a burst and a receiver that falls behind loses what its socket buffer cannot hold; 0 joins service datagrams only") \
    X(receive_gather_pause, short_duration, "0s", applied, "Time for which the engine makes no further receive call when datagrams came faster than one per 10us since the last look (at least 2 of them), so that more collect in the socket buffer and one call takes them: fewer calls, at a delay of up to the pause; at a lower rate no call is delayed; 0 (no pause) to 10ms") \
    X(receive_coalescing, flag, "true", applied, "Ask the kernel to hand several datagrams of one sender over as one message (UDP_GRO), which the engine cuts into the same datagrams again: fewer trips through the socket per datagram, the same datagrams handled; the receive slots are then at most 64 of 65535 bytes each (receive_slots can lower their number) in place of receive_slots of block_size + 20 bytes") \
    X(max_confirmation_datagrams_per_peer, count, "32", applied, "Datagrams of confirmation entries for one peer in one round of sends; a datagram carries block_size / 8 - 2 one-word entries; 1 to 65536") \
    X(max_closing_datagrams_per_peer, count, "4", applied, "Closing notices for one peer in one round of sends; a notice names block_size / 8 - 1 refused ids; 1 to 65536") \
    X(max_rx_held_datagrams, count, "100000", applied, "Received datagrams a packet filter (config::filter) holds back at once; one it delays beyond that is dropped and counted filter_rx_dropped; nothing is allocated in advance; 1 to 16777216") \
    X(max_backoff_doublings, count, "6", applied, "Times a wait doubles at most: the k-th wait after a send of a data datagram (base packet_retransmission_timeout), of a confirmation or of a refused id (base peer_heartbeat_delay) is the base times 2^min(k, this); 0: every wait is the base; 0 to 16") \
    X(max_datagrams_in_flight, count, "2048", applied, "Datagrams to one peer sent and not yet confirmed: messages of one datagram and blocks of larger ones. A first transmission waits for a free place, its message staying queued; a retransmission is of a datagram already counted. Peers do not share places. When nothing of the peer was confirmed for the time the retransmissions of a message take, a queued message that has waited as long ends as timed out, never sent. 0: no limit") \
    X(watermark_announce_ids, count, "1024", applied, "A heartbeat carries the watermark to a peer when it has advanced this many ids past the last one sent to it and no confirmation datagram carries it, so that the peer's records of confirmed ids stay few; 0: the watermark goes with confirmations and periodic heartbeats only") \
    X(early_retransmission_distance, count, "64", applied, "A message of one datagram is sent again at once, before its timer, when a message this many ids later is confirmed; a block likewise when a progress report shows a block this many blocks later. Once for each, and the retries and the time of a timeout are not changed. A datagram that is only late by more is sent twice. 0: timers only") \
    X(confirmation_hold_percent, count, "50", applied, "While more than this share of max_rx_queue waits for receive(), the confirmations of received messages are held back, so that senders with a limit in flight stop instead of filling the queue until it drops; block progress reports, heartbeats and closing notices go on, and a closing context holds nothing. 0: never held; 0 to 100") \
    X(blocks_per_progress_report, count, "256", applied, "Receiver: a progress report of a message that is not complete goes at once when this many new blocks of it arrived since the last one (and otherwise at most once per peer_heartbeat_delay). At most half of the receiver's own max_datagrams_in_flight counts, if that is not 0, so that ends configured alike report within the limit; a sender whose limit is below the receiver's count sends a large message one limit per report period. 0: by the time only")
// NOLINTEND(cppcoreguidelines-macro-usage)

// clang-format on

// NOLINTBEGIN(modernize-use-nodiscard): the declarations are part of the interface as published
struct config
{
    // Local IPv4 address and port to bind. Port 0 lets the system choose
    // (see context::local_endpoint()).
    endpoint listen;

    // NOLINTBEGIN(cppcoreguidelines-avoid-magic-numbers): the documented defaults of the keys
    // Timings.
    // unused-symbol-ok: reserved key (MDP_CONFIG_KEYS), accepted and stored
    std::chrono::milliseconds peer_start_heartbeat_timeout{ 30'000 }; // reserved
    std::chrono::milliseconds peer_heartbeat_delay{ 100 };
    // The base of the repeats of confirmation entries; 0: peer_heartbeat_delay (confirmation_repeat_base()).
    std::chrono::milliseconds confirmation_repeat_delay{ 0 };
    std::chrono::milliseconds peer_heartbeat_timeout{ 10'000 };
    // unused-symbol-ok: reserved key (MDP_CONFIG_KEYS), accepted and stored
    std::chrono::milliseconds max_confirmation_delay{ 10 }; // reserved
    std::chrono::milliseconds packet_retransmission_timeout{ 200 };
    uint32_t retransmission_retry_limit = 10;

    checksum_mode checksum = checksum_mode::off;

    // Sizes, in bytes.
    // Payload of a full datagram: 1024, 4096 or 8192. Both ends use the same.
    size_t block_size = block_size_small;
    // 0: the largest the block size allows (max_message_size_for(block_size)).
    size_t max_message_size = 0;

    // Resources.
    size_t max_enqueued_messages = 8'192;
    size_t max_enqueued_packets = 131'072;
    size_t max_pending_confirmations = 1'000'000;
    size_t max_rx_queue = 16'384;
    size_t max_incomplete_messages = 1024;
    // 0: four times message_size_limit().
    size_t max_reassembly_bytes = 0;
    std::chrono::milliseconds reassembly_timeout{ 30'000 };
    size_t max_tracked_messages = 100'000;
    size_t max_pending_events = 100'000;
    // The memory of the instance in bytes, all of it made at start (docs/memory.md), and the most peers it has at once.
    size_t memory_limit = size_t{ 1 } << 30U;
    size_t max_peers = 64;

    // Socket buffers, in bytes.
    size_t socket_receive_buffer = size_t{ 16 } * 1024 * 1024;
    size_t socket_send_buffer = size_t{ 16 } * 1024 * 1024;

    // Datagram slots: allocated once with the context, never resized.
    // Messages one recvmmsg() call takes at most (1 to 65536); with receive_coalescing no more than 64.
    size_t receive_slots = 1024;
    // Datagrams the engine prepares in one round at most (1 to 65536).
    size_t send_slots = 2048;

    // The datagrams for one peer in one round of sends, at most (each 1 to 65536): of data, of
    // confirmation entries and of closing notices.
    size_t max_data_datagrams_per_peer = 62;
    // The share of that round (percent, 1 to 100) that the blocks of larger messages keep while a queued
    // message waits; the queued messages are started with the rest.
    size_t block_share_percent = 50;
    // The engine's reading of the clock for what it receives: per datagram, or per receive call.
    receive_clock_source receive_clock = receive_clock_source::call;

    // Datagrams and bytes are counted per peer as well as for the instance (true), or for the instance only.
    bool peer_traffic_counters = true;

    // When the engine holds data back to gather it, and its numbers: the pause (0 to 10 ms), the interval (0 to 1 s)
    // and the fewest datagrams (1 to 65536); see send_wait_policy.
    send_wait_policy send_wait = send_wait_policy::gather_by_rate;
    std::chrono::microseconds send_wait_pause{ 200 };
    std::chrono::microseconds send_wait_interval{ 10 };
    size_t send_wait_min_datagrams = 2;
    // The payload of a datagram is read by the kernel from the message's buffer (true) or from a copy in its slot.
    bool send_from_payload = false;
    // Datagrams of equal size to one peer go to the kernel as one message (UDP_SEGMENT) when true.
    bool send_segmentation = true;
    // The longest message whose datagrams are joined that way; the blocks of a longer one are sent one by one.
    size_t send_segmentation_max_message = size_t{ 4 } << 20U;
    // The time the engine makes no further receive call while datagrams come fast (0: none; at most 10 ms).
    std::chrono::microseconds receive_gather_pause{ 0 };
    // The kernel may hand several datagrams of one sender over as one message (UDP_GRO) when true.
    bool receive_coalescing = true;
    size_t max_confirmation_datagrams_per_peer = 32;
    size_t max_closing_datagrams_per_peer = 4;

    // Received datagrams the packet filter holds back at once, at most (1 to 16777216): one it delays beyond that
    // is dropped (and sent again by its sender).
    size_t max_rx_held_datagrams = 100000;

    // The waits of the back-offs (of data, of confirmations, of refused ids) double this many times at most
    // (0 to 16).
    uint32_t max_backoff_doublings = 6;

    // What bounds and repairs a stream (docs/protocol.md, "Pacing and repair"); 0 turns each off.
    size_t max_datagrams_in_flight = 2048;
    size_t watermark_announce_ids = 1024;
    size_t early_retransmission_distance = 64;
    size_t confirmation_hold_percent = 50;
    size_t blocks_per_progress_report = 256;

    // CPU the engine thread is pinned to (sched affinity of the thread); -1: not
    // pinned. The thread is named "mdp-engine".
    int engine_cpu = -1;

    // How the engine, and a call that waits, spend the time with nothing to do (see engine_idle_policy), and how long
    // the spin of spin_then_sleep lasts (0 to 10 ms).
    engine_idle_policy engine_idle = engine_idle_policy::spin_then_sleep;
    std::chrono::microseconds engine_spin{ 50 };
    // NOLINTEND(cppcoreguidelines-avoid-magic-numbers)

    // Timing (see mdp/stats.h): histograms of the latencies of the messages, per
    // peer and for the instance; and a ring of the last `message_trace_capacity`
    // messages with their stamps (0: none). Both off by default: nothing is
    // stamped, stored or allocated for them.
    bool latency_histograms = false;
    size_t message_trace_capacity = 0;

    // Recovery (see mdp/stats.h): distributions of retransmission latency, retries per
    // message and per block, recovery time and reorder distance, per peer and for the
    // instance. Off by default: nothing is tracked, stored or allocated for them.
    bool recovery_histograms = false;

    // Called at most once, from the engine thread, when the instance fails by
    // itself (see context.h, "Errors"). Must not call stop() or destroy the
    // context. May be empty: the error is then only available through
    // context::last_error().
    std::function<void(const error&)> on_error;

    log_config log;

    // Called from the engine thread, without library locks held, when an
    // unpinned, idle peer is evicted from the peer table (see context.h, "Peers").
    std::function<void(peer_id, const endpoint&)> on_peer_evicted;

    // Called without library locks held when a peer started a new run: from
    // the engine thread when it announced a greater incarnation (see context.h,
    // "Peers"), and on the caller's thread from inside context::reset_peer().
    // The peer keeps its id; what the application kept per peer (expected
    // sequence numbers, say) is stale.
    // The messages that ended because of it are reported before the call.
    std::function<void(peer_id, const endpoint&)> on_peer_restarted;

    // Optional packet filter hook, off when empty; see packet_filter.
    packet_filter filter;

    // Optional source of the MTU, off when empty (the system is asked); see mtu_lookup.
    mtu_lookup mtu_source;

    // The values in effect: max_message_size and max_reassembly_bytes with the
    // 0 defaults resolved.
    size_t message_size_limit() const { return max_message_size != 0 ? max_message_size : max_message_size_for(block_size); }
    size_t reassembly_limit() const { return max_reassembly_bytes != 0 ? max_reassembly_bytes : 4 * message_size_limit(); }
    std::chrono::milliseconds confirmation_repeat_base() const
    {
        return confirmation_repeat_delay.count() != 0 ? confirmation_repeat_delay : peer_heartbeat_delay;
    }

    // The string form is "key=value" pairs separated by newlines or semicolons;
    // blanks around keys and values are ignored and a line starting with '#' is
    // a comment. Keys are those of MDP_CONFIG_KEYS; keys that are absent keep
    // their defaults. Callbacks and hooks have no string form.
    // Throws std::invalid_argument for an unknown key, a malformed or
    // out-of-range value, or a duplicated key.
    static config from_string(const std::string& text);
    static config from_dict(const std::map<std::string, std::string>& dict);

    // Every key of MDP_CONFIG_KEYS, in that order, one "key=value" per line;
    // from_string(c.to_string()).to_string() == c.to_string().
    std::string to_string() const;
    std::map<std::string, std::string> to_dict() const;
};
// NOLINTEND(modernize-use-nodiscard)

} // namespace mdp
