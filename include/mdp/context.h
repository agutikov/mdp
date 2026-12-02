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
 *
 * Logging and statistics
 *   config::log selects the level and the sink of the instance's log lines;
 *   stats_snapshot() returns the counters and gauges (mdp/stats.h).
 */

#include "mdp/config.h"
#include "mdp/stats.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>

namespace mdp {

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

    // Counters and gauges of the instance and of every peer (see stats.h).
    // Safe to call from any thread at any time, also after stop().
    stats stats_snapshot() const;

    size_t peer_count() const;

    struct impl;

private:
    std::unique_ptr<impl> impl_;
};

} // namespace mdp
