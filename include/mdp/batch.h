#pragma once

/*
 * The batch calls: messages of one datagram, many to a call, written and read in the library's own memory.
 *
 *   sending     context::open_sender(peer) gives a batch_sender: claim() slots, write the messages into them,
 *               commit() them, learn from completed() how they ended.
 *   receiving   context::open_receiver() gives the batch_receiver: take() views of received messages, read them,
 *               release() them in the order they were taken.
 *
 * They are beside the calls of mdp/context.h, on the same context and the same peers, and none of the two is the
 * default: docs/api.md says what each costs and when which.
 *
 * Sending
 *   A slot is capacity() bytes (config::block_size): a message of this interface is one datagram. claim(want)
 *   makes the sender hold up to `want` free slots and returns them, oldest first; those claimed before and not
 *   committed are among them. commit(n) sends the first n slots held, send_slot::size bytes each; their ids are
 *   consecutive. Ids are given at commit: send() and commit() draw from one sequence per peer in the order of the
 *   calls, and a slot never committed uses none. A committed slot is the library's again.
 *
 *   completed() hands out how committed messages ended, as ranges of ids with one outcome. The outcomes of
 *   committed messages come only here, never as events of context::poll_events(); those of send() only there.
 *   context::message_state() answers for both. A batch_sender does not run out of room for outcomes: the messages
 *   committed and not yet reported by completed() count against config::max_enqueued_messages, so that claim()
 *   returns queue_full until they are read. Nothing is dropped.
 *
 *   A slot held (claimed, not committed) counts against config::max_enqueued_messages for claim() and
 *   context::send() alike, until it is committed or the sender is destroyed.
 *
 * Receiving
 *   take() hands out the messages that arrived and were not handed out, from all peers in arrival order, as views
 *   into the library's memory; nothing is copied or allocated for them. A view's bytes are valid until it is
 *   released. release(n) gives back the n oldest held. A message held counts as one waiting in the delivery queue:
 *   against config::max_rx_queue and the mark above which confirmations are held back
 *   (config::confirmation_hold_percent), and it keeps its peer's record from eviction. context::receive() may be
 *   called beside it: each message goes to one of the two, and the room of what receive() took while views are held
 *   is freed when the views before it are released.
 *
 * Restarts and stopping
 *   Messages committed and sent but not confirmed when the peer restarts end as peer_restarted; queued ones go to
 *   the new run; claimed slots and views stay as they are. commit() either is wholly before the stop of the context,
 *   and then its messages are part of what the stop settles, or returns `stopped` with nothing accepted. After a
 *   stop(timeout) that returned true every committed message has its outcome in completed(). stop(timeout) waits for
 *   every received message to be handed out, not released: views held stay valid, what was never handed out is
 *   dropped and counted.
 *
 * Threads
 *   One object is used by one thread at a time. Different objects, and any call of context, may be used from other
 *   threads at the same time. An object keeps the memory of its context alive and may be destroyed after it; claim()
 *   and commit() then answer `stopped`.
 */

#include "mdp/messages.h"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>

namespace mdp {

/// One slot of a batch_sender: where one message is written.
struct send_slot
{
    std::byte* data = nullptr; ///< capacity() bytes to write the message into
    uint32_t size = 0;         ///< bytes of the message; set by the application before commit()
};

struct claim_result
{
    send_status status = send_status::ok; ///< with no slot: why
    std::span<send_slot> slots;           ///< valid until the next claim() or commit()
};

struct commit_result
{
    send_status status = send_status::ok; ///< why fewer than asked for were accepted
    msg_id first = 0;                     ///< the id of the first one accepted; 0 when none was
    size_t count = 0;                     ///< messages accepted: ids first .. first + count - 1
};

/// The messages first .. first + count - 1 ended with `outcome`.
struct completion
{
    msg_id first = 0;
    uint32_t count = 0;
    event_type outcome = event_type::delivered;
};

/// A received message in the library's memory.
struct received_view
{
    peer_id peer = 0;
    msg_id id = 0;
    std::span<const std::byte> payload;
};

class batch_sender
{
public:
    struct state; // the library's

    explicit batch_sender(std::unique_ptr<state> s);
    batch_sender(batch_sender&& other) noexcept;
    batch_sender& operator=(batch_sender&& other) noexcept;
    batch_sender(const batch_sender&) = delete;
    batch_sender& operator=(const batch_sender&) = delete;
    ~batch_sender(); ///< gives back the slots held

    /// Holds up to `want` free slots and returns them, oldest first.
    claim_result claim(size_t want);

    /// Sends the first `n` slots held. Stops before one whose size is 0 (empty_message) or above capacity()
    /// (message_too_large): it and those after it stay held.
    commit_result commit(size_t n);

    /// Writes into `out` how committed messages ended and returns the number of ranges. With a timeout it waits for the
    /// first; it returns at once when no committed message awaits an outcome.
    size_t completed(std::span<completion> out, std::chrono::milliseconds timeout = std::chrono::milliseconds(0));

    /// Bytes of a slot: config::block_size.
    [[nodiscard]] size_t capacity() const;

    [[nodiscard]] peer_id peer() const;

private:
    std::unique_ptr<state> state_;
};

class batch_receiver
{
public:
    struct state; // the library's

    explicit batch_receiver(std::unique_ptr<state> s);
    batch_receiver(batch_receiver&& other) noexcept;
    batch_receiver& operator=(batch_receiver&& other) noexcept;
    batch_receiver(const batch_receiver&) = delete;
    batch_receiver& operator=(const batch_receiver&) = delete;
    ~batch_receiver(); ///< releases every view held

    /// Up to `max` messages not handed out before; waits up to `timeout` for the first. The span is valid until the next
    /// take(), the bytes of each view until it is released.
    std::span<const received_view> take(size_t max, std::chrono::milliseconds timeout = std::chrono::milliseconds(0));

    /// Releases the `n` oldest views held; returns how many were released.
    size_t release(size_t n);

    /// Views taken and not released.
    [[nodiscard]] size_t held() const;

private:
    std::unique_ptr<state> state_;
};

} // namespace mdp
