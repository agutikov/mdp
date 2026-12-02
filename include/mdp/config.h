#pragma once

/*
 * MDP configuration of one instance (see mdp/context.h).
 */

#include "asio/ip/udp.hpp"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>

namespace mdp {

using endpoint = asio::ip::udp::endpoint;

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

struct config
{
    // Local address and port to bind. Port 0 lets the system choose
    // (see context::local_endpoint()).
    endpoint listen;

    // When set, the sender thread generates load towards this address:
    // `load_messages` data messages of 1024 bytes, then only service packets.
    std::optional<endpoint> load_target;
    int64_t load_messages = 1'000'000'000;

    // Called at most once, from a library thread, when the instance fails by
    // itself (see context.h, "Errors"). Must not call stop() or destroy the
    // context. May be empty: the error is then only available through
    // context::last_error().
    std::function<void(const error&)> on_error;

    log_config log;
};

} // namespace mdp
