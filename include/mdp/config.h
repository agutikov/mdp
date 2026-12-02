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
};

} // namespace mdp
