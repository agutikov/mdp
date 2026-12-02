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
#include <span>
#include <string>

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
enum class error_code
{
    receive_failed,         // recvmmsg() failed with an unrecoverable errno
    send_failed,            // sendmmsg() failed with an unrecoverable errno
    confirmations_overflow, // more than 1,000,000 unacknowledged confirmations for one peer
};

struct error
{
    error_code code;
    int sys_errno = 0; // errno of the failed call, 0 if none
    std::string message;
};

// Severity of a log line; a line is written when its level is at or below the
// configured one. `trace` lines exist only in a library built with
// -Dmdp_trace=true (see trace_compiled()); without it `trace` behaves as
// `debug`.
enum class log_level
{
    off,
    error,
    warn,
    info,
    debug,
    trace,
};

const char* to_string(log_level level);

// Parses "off", "error", "warn", "info", "debug", "trace". Throws
// std::invalid_argument for anything else.
log_level parse_log_level(const std::string& name);

// True when the library was built with -Dmdp_trace=true.
bool trace_compiled();

// Where the log of one instance goes. One line per call, no trailing newline:
//   <UTC timestamp, microseconds> <level> <instance> <component> <message>
// where <instance> is the local address and port of the instance.
// Sink: `callback` if set; else `file` (appended to) if not empty; else stderr.
// The callback is called from library threads, one call at a time per
// instance; it must not call back into the context.
struct log_config
{
    log_level level = log_level::info;
    std::string file;
    std::function<void(log_level level, const std::string& line)> callback;
};

// What a packet filter does with one datagram.
struct filter_verdict
{
    bool drop = false;
    bool duplicate = false;
    std::chrono::microseconds delay{ 0 };
};

enum class filter_direction
{
    tx,
    rx,
};

// Optional hook to drop, duplicate or delay datagrams on the way out and in
// (loss tests without privileges). NOT IMPLEMENTED: the type is declared so
// that the configuration is complete; a context constructed with a filter set
// throws std::invalid_argument.
using packet_filter = std::function<filter_verdict(filter_direction, const endpoint&, std::span<const std::byte> datagram)>;

// clang-format off

// The keys of the string/dictionary form of the configuration (see
// config::from_string): X(name, kind, default, status, description).
//   kind:   endpoint ("ip:port", IPv4), duration ("<n>ms" or "<n>s"), size
//           (bytes, optional K/M/G suffix of powers of 1024 on input), count,
//           level (log_level name), text
//   status: applied  - the value changes what the library does
//           reserved - accepted and stored, not used yet
// docs/config-keys.md is generated from this list.
#define MDP_CONFIG_KEYS(X) \
    X(listen, endpoint, "0.0.0.0:0", applied, "Local IPv4 address and port to bind; port 0 lets the system choose") \
    X(log_level, level, "info", applied, "Log level: off, error, warn, info, debug, trace") \
    X(log_file, text, "", applied, "File the log is appended to; empty means standard error") \
    X(peer_start_heartbeat_timeout, duration, "30s", reserved, "How long a newly connected peer may stay silent before it is considered lost") \
    X(peer_heartbeat_delay, duration, "100ms", applied, "Interval between service packets to a peer and base of the confirmation retransmission back-off") \
    X(peer_heartbeat_timeout, duration, "10s", reserved, "How long a known peer may stay silent before it is considered lost") \
    X(max_confirmation_delay, duration, "10ms", reserved, "Longest time a received message waits before it is confirmed") \
    X(packet_retransmission_timeout, duration, "200ms", reserved, "Time after which an unconfirmed data packet is sent again") \
    X(retransmission_retry_limit, count, "10", reserved, "Retransmissions of a data packet before the message is reported as timed out") \
    X(max_message_size, size, "1024", applied, "Largest message payload accepted by send(); at most 1024 (one packet) in this version") \
    X(min_packet_size, size, "64", reserved, "Smallest datagram payload used when packets are packed") \
    X(max_packet_size, size, "1024", reserved, "Largest datagram payload") \
    X(max_enqueued_messages, count, "100000", applied, "Messages waiting to be sent to one peer, and received messages waiting for the application from one peer; beyond it send() fails with queue_full and received messages are dropped") \
    X(max_enqueued_packets, count, "65536", reserved, "Datagrams prepared for the kernel at once") \
    X(max_tracked_messages, count, "100000", applied, "Messages per peer whose state message_state() can report; older ones read as unknown") \
    X(max_pending_events, count, "100000", applied, "Events waiting for poll_events(); beyond it the oldest are dropped") \
    X(socket_receive_buffer, size, "16777216", applied, "Kernel receive buffer of the UDP socket in bytes (the kernel may cap it)") \
    X(socket_send_buffer, size, "16777216", applied, "Kernel send buffer of the UDP socket in bytes (the kernel may cap it)")

// clang-format on

struct config
{
    // Local IPv4 address and port to bind. Port 0 lets the system choose
    // (see context::local_endpoint()).
    endpoint listen;

    // Timings.
    std::chrono::milliseconds peer_start_heartbeat_timeout{ 30'000 }; // reserved
    std::chrono::milliseconds peer_heartbeat_delay{ 100 };
    std::chrono::milliseconds peer_heartbeat_timeout{ 10'000 };     // reserved
    std::chrono::milliseconds max_confirmation_delay{ 10 };         // reserved
    std::chrono::milliseconds packet_retransmission_timeout{ 200 }; // reserved
    uint32_t retransmission_retry_limit = 10;                       // reserved

    // Sizes, in bytes.
    size_t max_message_size = 1024;
    size_t min_packet_size = 64;   // reserved
    size_t max_packet_size = 1024; // reserved

    // Resources.
    size_t max_enqueued_messages = 100'000;
    size_t max_enqueued_packets = 65'536; // reserved
    size_t max_tracked_messages = 100'000;
    size_t max_pending_events = 100'000;

    // Socket buffers, in bytes.
    size_t socket_receive_buffer = 16 * 1024 * 1024;
    size_t socket_send_buffer = 16 * 1024 * 1024;

    // Called at most once, from a library thread, when the instance fails by
    // itself (see context.h, "Errors"). Must not call stop() or destroy the
    // context. May be empty: the error is then only available through
    // context::last_error().
    std::function<void(const error&)> on_error;

    log_config log;

    // Called when an unpinned, idle peer is evicted from the peer table.
    // NOT CALLED by this version: peers are never evicted yet.
    std::function<void(peer_id, const endpoint&)> on_peer_evicted;

    // Optional packet filter hook. NOT IMPLEMENTED, see packet_filter.
    packet_filter filter;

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

} // namespace mdp
