#pragma once

/*
 * MDP - Message Delivery Protocol: the entry point of the library.
 *
 * A context is one instance of the protocol: it owns a UDP socket (IPv4), one thread (the engine), the peer table, the
 * counters and the configuration. Every member function may be called from any thread at any time.
 *
 * docs/api.md describes the behaviour: lifecycle and errors, delivery and pacing, stopping, the MTU, peers and restarts,
 * threads. The calls that move many messages at a time are in mdp/batch.h, the statistics in mdp/stats.h.
 */

#include "mdp/batch.h"
#include "mdp/config.h"
#include "mdp/messages.h"
#include "mdp/stats.h"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace mdp {

// NOLINTBEGIN(modernize-use-nodiscard): the declarations are part of the interface as published
// NOLINTNEXTLINE(cppcoreguidelines-special-member-functions): neither copied nor moved
class context
{
public:
    /// Binds the socket. Throws std::invalid_argument for a configuration it cannot honour, std::system_error when the
    /// socket cannot be set up and mdp::mtu_error when the interface it is bound to cannot carry the largest datagram.
    explicit context(config cfg);
    ~context(); ///< calls stop()

    context(const context&) = delete;
    context& operator=(const context&) = delete;

    /// Starts the engine thread. Throws std::logic_error when the context was started or stopped before and
    /// std::system_error when the thread cannot be created or pinned; one that fails after the thread was running leaves
    /// the context stopped.
    void start();

    /// Stops the engine and joins its thread; idempotent, and a stopped context cannot be started again. With a positive
    /// `drain_timeout` the stop sequence runs first (docs/api.md, "Stopping"), with this budget for the network part and
    /// for the application part; true when nothing was left.
    bool stop(std::chrono::milliseconds drain_timeout = std::chrono::milliseconds(0));

    /// The same with a budget of its own for each part of the sequence: the network part (closing, the peers' last
    /// confirmations) and the application part (receive() takes the queue).
    bool stop(std::chrono::milliseconds network_timeout, std::chrono::milliseconds application_timeout);

    // The bound local address (useful when config::listen has port 0).
    endpoint local_endpoint() const;

    /// The incarnation of this run of the instance: 56 bits, never 0, greater
    /// for a later start (milliseconds since the epoch in the high 42 bits, the
    /// low 14 bits of the process id below). Every confirmation announces it;
    /// a peer that sees a greater one from an address knows the old run is gone.
    uint64_t incarnation() const;

    /// Whether the engine stopped itself on an error, and the first such error (docs/api.md, "Errors").
    bool failed() const;
    std::optional<error> last_error() const;

    // Counters and gauges of the instance and of every peer (see stats.h).
    // Safe to call from any thread at any time, also after stop().
    stats stats_snapshot() const;

    // Appends the records of the message trace (config::message_trace_capacity,
    // see mdp/stats.h) to `out`, oldest first; returns how many. Nothing when the
    // trace is off. Safe from any thread at any time, also after stop().
    size_t message_trace(std::vector<message_record>& out) const;

    size_t peer_count() const;

    /// @name Peers
    /// @{

    /// Adds the peer at `address` if needed and pins it. Returns its id. Throws
    /// std::invalid_argument for an address that is not IPv4 and mdp::mtu_error when the
    /// route to `address` cannot carry the largest datagram (docs/api.md, "Datagram size and
    /// the MTU"); nothing is sent to it then.
    peer_id connect(const endpoint& address);

    /// Unpins a peer so that it may be evicted when idle (docs/api.md, "Peers"). Returns
    /// false for an unknown id. Queued messages are still sent.
    bool disconnect(peer_id peer);

    /// Ignores (`blocked` true) or accepts again (false) the datagrams from
    /// `address`; creates the peer record if it does not exist. Throws
    /// std::invalid_argument for an address that is not IPv4.
    void blacklist(const endpoint& address, bool blocked = true);

    /// Starts a new run toward the peer at `address`: this instance announces a
    /// new, greater incarnation to it (the same application resetting the
    /// counters of the pair). Every message still unconfirmed to that peer ends
    /// as peer_restarted, what was received from it and not yet settled is
    /// forgotten, and the peer does the same on its side when it sees the new
    /// incarnation. Message ids to the peer continue. Returns false when there is
    /// no peer at `address`.
    bool reset_peer(const endpoint& address);

    std::vector<peer_info> peers(peer_selection which = peer_selection::all) const;
    std::optional<peer_info> peer(peer_id id) const;
    /// @}

    /// @name Sending
    /// @{

    /// Copies `payload` and queues it for one peer. `status` of the result tells whether it
    /// was accepted; if so `id` is the message id.
    sent_message send(peer_id peer, std::span<const std::byte> payload);

    /// Queues `payload` for each of `peers` (copied once for each). One result per peer,
    /// in order; each is independent (one peer can be full while another accepts).
    std::vector<sent_message> send(std::span<const peer_id> peers, std::span<const std::byte> payload);

    /// Queues several messages, each to its own set of peers. One result per
    /// (message, peer), message by message.
    std::vector<sent_message> send_batch(std::span<const outgoing_message> messages);
    /// @}

    /// @name The batch calls (mdp/batch.h)
    /// @{

    /// The batch sender of `peer`, which is not evicted while it exists. None when the id is unknown or a sender is open
    /// for the peer.
    std::optional<batch_sender> open_sender(peer_id peer);

    /// The receiver of views of the received messages. None when one is open.
    std::optional<batch_receiver> open_receiver();
    /// @}

    /// @name Receiving
    /// @{

    /// Appends up to `max` received messages to `out`; waits up to `timeout`
    /// for the first one when none is queued (0 = do not wait). Returns the
    /// number appended; returns early when the context is stopped.
    size_t receive(std::vector<received_message>& out,
                   size_t max,
                   std::chrono::milliseconds timeout = std::chrono::milliseconds(0));
    /// @}

    /// @name Events and message states
    /// @{

    /// Appends up to `max` events to `out`, oldest first; waits as receive().
    size_t poll_events(std::vector<event>& out, size_t max, std::chrono::milliseconds timeout = std::chrono::milliseconds(0));

    /// State of one message; `unknown` for an unknown peer or id.
    message_status message_state(peer_id peer, msg_id id) const;

    /// States of the listed ids, in order.
    std::vector<message_status> message_states(peer_id peer, std::span<const msg_id> ids) const;

    /// States of all messages still tracked for the peer, by id.
    std::vector<message_info> message_states(peer_id peer) const;
    /// @}

    struct impl;

private:
    // Shared with the objects of mdp/batch.h, which may outlive the context.
    std::shared_ptr<impl> impl_;
};
// NOLINTEND(modernize-use-nodiscard)

} // namespace mdp
