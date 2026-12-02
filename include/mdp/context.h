#pragma once

/*
 * MDP - Message Delivery Protocol.
 *
 * A context is one instance of the protocol: it owns the UDP socket, the
 * receiver thread (recvmmsg), the sender thread (sendmmsg), the peer table,
 * the counters and the configuration. A process may hold any number of
 * contexts; each needs its own local port. No state is shared between
 * contexts and the library has no mutable global state.
 *
 * Lifecycle
 *   context c(cfg);   binds the socket; throws std::system_error on failure
 *   c.start();        starts the two threads; throws std::logic_error if
 *                     already started, std::system_error if a thread cannot
 *                     be created
 *   c.stop();         stops both threads and joins them; idempotent; returns
 *                     after the threads have exited. A stopped context
 *                     cannot be started again.
 *   ~context()        calls stop()
 *
 * Errors
 *   Setup errors (bind, resolve, thread creation) are thrown as exceptions
 *   from the constructor, start() and resolve(). Errors that happen later in
 *   the library threads (an unrecoverable recvmmsg()/sendmmsg() errno, or more
 *   than 1,000,000 unacknowledged confirmations for one peer) never end the
 *   process: the instance records the first such error, stops both of its
 *   threads, calls config::on_error (if set) from the failing thread, and
 *   reports it through failed() / last_error(). stop() and the destructor
 *   still work (and join) after a failure.
 */

#include "mdp/config.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>

namespace mdp {

struct counters
{
    uint64_t sent_packets = 0;
    uint64_t sent_bytes = 0;
    uint64_t received_packets = 0;
    uint64_t received_bytes = 0;
    uint64_t data_packets = 0; // received data (non-service) messages
    uint64_t data_bytes = 0;
};

class context
{
public:
    explicit context(config cfg);
    ~context();

    context(const context&) = delete;
    context& operator=(const context&) = delete;

    void start();
    void stop();

    // The bound local address (useful when config::listen has port 0).
    endpoint local_endpoint() const;

    bool failed() const;
    std::optional<error> last_error() const;

    counters snapshot() const;
    size_t peer_count() const;

    // Prints the packet rates (since the previous call) and the peers to stdout.
    void print_state();

    struct impl;

private:
    std::unique_ptr<impl> impl_;
};

} // namespace mdp
