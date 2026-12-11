#pragma once

/*
 * MDP - Message Delivery Protocol.
 *
 * A context is one instance of the protocol: it owns the UDP socket, one thread
 * (the engine: recvmmsg, the protocol, sendmmsg), the peer table, the counters
 * and the configuration. A process may hold any number of
 * contexts; each needs its own local port. No state is shared between
 * contexts and the library has no mutable global state.
 *
 * Lifecycle
 *   context c(cfg);   binds the socket; throws std::system_error on failure, and
 *                     mdp::mtu_error when the interface it is bound to cannot
 *                     carry the largest datagram (see "Datagram size and the MTU")
 *   c.start();        starts the engine thread; throws std::logic_error if
 *                     already started or stopped, std::system_error if the
 *                     thread cannot be created or pinned. A start() that fails
 *                     after the thread was running leaves the context stopped.
 *   c.stop();         stops the engine and joins it; idempotent; returns after
 *                     the thread has exited. A stopped context
 *                     cannot be started again. stop(timeout) first runs the
 *                     stop sequence: see "Stopping".
 *   ~context()        calls stop()
 *
 * Errors
 *   Setup errors (bind, resolve, thread creation) are thrown as exceptions
 *   from the constructor, start() and resolve(). Errors that happen later in
 *   the engine thread (an unrecoverable recvmmsg()/sendmmsg() errno, or more
 *   than config::max_pending_confirmations unacknowledged confirmations for one peer) never end the
 *   process: the instance records the first such error, stops its engine,
 *   calls config::on_error (if set) from the engine thread, and
 *   reports it through failed() / last_error(). stop() and the destructor
 *   still work (and join) after a failure.
 *
 * Peers
 *   A peer is a remote UDP address (IPv4 only). Peers are created by
 *   connect() and by the first datagram from an unknown address, up to
 *   config::max_peers at once. connect()
 *   pins the peer: a pinned peer is never evicted. A peer that is not pinned
 *   and not blacklisted is evicted (config::on_peer_evicted is called) when it
 *   has been silent for config::peer_heartbeat_timeout and nothing is held for
 *   it or from it: no queued or unconfirmed message, no
 *   confirmation still owed or waiting to be passed by a watermark. A datagram
 *   from an evicted peer creates it again with a new id. A peer id is valid
 *   until the peer is evicted. blacklist() makes the context ignore an address:
 *   its datagrams are dropped without a reply and send() to it fails.
 *
 * Datagram size and the MTU
 *   IP never fragments a datagram of the library (the socket is created with
 *   IP_PMTUDISC_DO): a datagram larger than the MTU is an error. The largest datagram
 *   is max_datagram_on_wire(block_size) bytes (28 + 20 + block_size). When the context
 *   is bound to one address, the MTU of that interface is checked at construction
 *   (mdp::mtu_error). connect() checks the MTU of the route to the address and throws
 *   mdp::mtu_error when it is too small; a peer that appears by a datagram is
 *   checked at its first datagram, before send() can see it, and, when too small, refused for data: send() to
 *   it returns send_status::datagram_exceeds_mtu and the error is logged and counted. A refusal of a peer that
 *   exists ends every message queued for it or not confirmed with the event datagram_exceeds_mtu.
 *   Other peers are not affected. When the kernel refuses a datagram while sending
 *   (EMSGSIZE: the path MTU dropped), that peer is refused the same way and every
 *   message to it that was queued or sent and unconfirmed ends with the event and
 *   state datagram_exceeds_mtu (the outcome is unknown); nothing is retried as it was
 *   and nothing is fragmented. connect() again takes a refusal back when the route
 *   now carries the datagram. config::mtu_source replaces the system's MTU answers.
 *
 * Restarts
 *   Every run of an instance has an incarnation (incarnation(): start time and
 *   process id, greater for a later start) that every confirmation announces,
 *   together with the incarnation of the peer's run it answers. Messages to a
 *   peer wait in the queue until the peer has answered this instance's
 *   incarnation (one that waits as long as a sent message would need to run
 *   out of retransmissions ends as a timeout). A peer that starts again on the
 *   same address announces a greater incarnation: it is recognised as a new
 *   run at once, without waiting for eviction. What was received from the old
 *   run is forgotten; messages to it that were not confirmed end with the
 *   event and state peer_restarted (outcome unknown); config::on_peer_restarted is
 *   called; the peer keeps its id and pin and message ids to it continue.
 *   Entries and the watermark of a confirmation count only when it answers
 *   this instance's current run. reset_peer() starts a new run toward one peer
 *   on purpose. Limits: data datagrams carry no incarnation, so one of the old
 *   run that is still on its way when the new run is recognised is taken as the
 *   new run's; a restarted peer whose clock stepped back looks older than its
 *   old run, and its confirmations are dropped (stale_incarnation, warned)
 *   until the old state is evicted.
 *
 * Sending and receiving
 *   send() / send_batch() copy the payload into storage owned by the
 *   library and return at once; the engine transmits it. A message sent
 *   to several peers gets an independent id and independent events per peer.
 *   Ids to one peer are 1, 2, 3, ... in the order of the calls. receive()
 *   returns the messages that arrived (from all peers, in arrival order);
 *   poll_events() returns what happened to the messages that were sent.
 *   Both have a polling form (timeout 0) and a blocking form that waits up to
 *   a timeout. Events and received messages are handed over only by these
 *   calls, never by a callback; the queues are bounded (config.h:
 *   max_enqueued_messages, max_rx_queue, max_pending_events).
 *   Delivery is reliable up to a limit: a message is kept and sent again until
 *   the peer confirms it (config::packet_retransmission_timeout, with growing
 *   waits, at most config::retransmission_retry_limit times), then reported
 *   with a timeout event and the state timed_out: the outcome is then unknown,
 *   the peer may have received it. The peer's application gets each message at
 *   most once, and exactly once when the sender is told delivered and the
 *   application goes on receiving. Messages
 *   arrive in the order they were received, not in id order. One confirmation
 *   ends a message: the event and state delivered mean the message is in the
 *   peer's application memory, so the sender may release its buffer; they do not
 *   say that the peer's application has called receive() or processed it.
 *   Beside these are the batch calls of mdp/batch.h (open_sender(),
 *   open_receiver()): the same peers, ids and wire, many messages to a call,
 *   written and read in the library's memory.
 *
 * Pacing (docs/protocol.md, "Pacing and repair"; 0 in a key turns its rule off)
 *   At most config::max_datagrams_in_flight datagrams to one peer are sent and
 *   not confirmed; what is more stays queued, and ends as a timeout, unsent,
 *   when the peer confirms nothing for as long as the retransmissions of a sent
 *   message take. A datagram is sent again before its timer when later ones are
 *   confirmed (config::early_retransmission_distance). While more than
 *   config::confirmation_hold_percent of max_rx_queue waits for receive(), the
 *   confirmations are held back and receive() releases them: an application that
 *   does not receive for the retransmissions' time makes its senders report
 *   timeouts for messages it will still get.
 *
 * Stopping
 *   stop() ends the engine at once: messages not yet confirmed stay
 *   unconfirmed, what is in the delivery queue stays there. stop(timeout) (or
 *   stop(network_timeout, application_timeout), one budget for each of the
 *   parts 2 and 3) runs a sequence so that what was confirmed is not lost:
 *   1. Closing. send(), and claim() and commit() of mdp/batch.h, return `stopped`. New peers are refused (no record, no
 *      reply) and so are new message ids from known peers (not stored, not
 *      confirmed). A closing notice tells every peer, which ends the messages
 *      the notice names as refused_by_peer (known not delivered: send them
 *      elsewhere) and those it still has queued for this context the same way.
 *      Messages already seen are finished: blocks of an incomplete message are
 *      taken, duplicates of confirmed ones are answered again; the messages this
 *      context sent run on to their confirmation or timeout.
 *   2. Network closed. When nothing seen is incomplete, nothing owed is pending,
 *      every peer's watermark has passed every id confirmed or refused to it
 *      (the peer has seen the confirmations) and a closing notice to every peer
 *      has been sent, or the network budget has passed, the engine stops and the
 *      socket is closed: the kernel drops what arrives later (a peer that still
 *      sends gets timeouts, outcome unknown). A notice is not confirmed: one lost
 *      on the way is not waited for.
 *   3. The application takes what is queued. receive() and batch_receiver::take()
 *      keep working during the whole sequence, from another thread than the one in
 *      stop(). stop() waits until every queued message was handed out, up to the
 *      application budget; what is left is dropped, counted in
 *      messages_dropped_at_stop and logged with the number. Views not released
 *      are not waited for and stay valid.
 *   It returns true when nothing was left: no own message pending, nothing owed,
 *   nothing incomplete, every peer saw the last confirmations and was sent a
 *   notice, nothing dropped.
 *   A budget of 0 for both is the immediate stop(); a network budget of 0 closes
 *   the socket at once and only drains the application. poll_events() and
 *   stats_snapshot() work after stop(); local_endpoint() keeps its value.
 *
 * Threads
 *   Every member function may be called from any thread at any time. Sends to
 *   one peer, and calls that take from one queue, are serialised among
 *   themselves; send(), receive(), poll_events() and message_state() do not
 *   wait for the engine, stats_snapshot() and reset_peer() wait until it is
 *   between two pieces of work. The library never calls back into the
 *   application while it holds a lock of its own; config callbacks run on the
 *   engine thread (see their documentation).
 *
 * Logging and statistics
 *   config::log selects the level and, optionally, the spdlog logger whose sinks the
 *   instance's log lines go to (one named logger per instance);
 *   stats_snapshot() returns the counters and gauges (mdp/stats.h).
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
    explicit context(config cfg);
    ~context();

    context(const context&) = delete;
    context& operator=(const context&) = delete;

    void start();

    /// Stops the engine, with the stop sequence when `drain_timeout` is positive (see "Stopping"; the same budget
    /// for the network part and for the application part); true when nothing was left.
    bool stop(std::chrono::milliseconds drain_timeout = std::chrono::milliseconds(0));

    /// The same with a budget of its own for each part of the sequence (see "Stopping"): the network part
    /// (closing, the peers' last confirmations) and the application part (receive() takes the queue).
    bool stop(std::chrono::milliseconds network_timeout, std::chrono::milliseconds application_timeout);

    // The bound local address (useful when config::listen has port 0).
    endpoint local_endpoint() const;

    /// The incarnation of this run of the instance: 56 bits, never 0, greater
    /// for a later start (milliseconds since the epoch in the high 42 bits, the
    /// low 14 bits of the process id below). Every confirmation announces it;
    /// a peer that sees a greater one from an address knows the old run is gone.
    uint64_t incarnation() const;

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
    /// route to `address` cannot carry the largest datagram (see "Datagram size and the
    /// MTU"); nothing is sent to it then.
    peer_id connect(const endpoint& address);

    /// Unpins a peer so that it may be evicted when idle (see "Peers"). Returns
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

    /// Queues `payload` for one peer. `status` of the result tells whether it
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
