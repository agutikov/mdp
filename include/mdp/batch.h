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
 * Messages of several blocks
 *   A message larger than one datagram (capacity() bytes) is sent as blocks. claim_message(bytes) holds the blocks of a whole
 *   message for the peer, all or none, and returns a handle whose blocks() are where the application writes it: block b at
 *   blocks()[b].data, capacity() bytes each but the last. commit_message() sends it with no copy by the library, and every
 *   transmission and retransmission reads the same blocks until the message ends; its blocks go back at that end, before
 *   completed() reports it. A handle destroyed uncommitted gives its blocks back. A message of one datagram claimed this way
 *   is one slot, as claim() has it.
 *
 *   take() hands a message of several blocks out as one view whose blocks are the library's own memory in index order, with
 *   `payload` empty; `blocks` of a message of one datagram holds that one. The blocks are valid until release(). The
 *   application reads them where they are (pwritev() takes block_view as it takes iovec) or has them copied into its own memory
 *   with linearize(). The library places each received datagram's payload into a block: that one copy of a message stays,
 *   and is counted (statistics `copies`).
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

#include <atomic>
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

/// One writable block of a message being claimed: `size` bytes of the message go in it.
struct block_span
{
    std::byte* data = nullptr;
    uint32_t size = 0;
};

/// One block of a received message, in the library's memory. The layout of `iovec`: a vectored call takes an array of them.
struct block_view
{
    const std::byte* data = nullptr;
    size_t size = 0;
};

/// A received message in the library's memory.
struct received_view
{
    peer_id peer = 0;
    msg_id id = 0;
    std::span<const std::byte> payload;          ///< the message when it is one datagram; empty when it has several blocks
    uint64_t size = 0;                           ///< bytes of the message
    std::span<const block_view> blocks;          ///< in index order; one for a message of one datagram
    std::atomic<uint64_t>* linearized = nullptr; ///< the context's count of the bytes linearize() has copied (set by take())
};

/// Copies the message of `v` into `out` and returns its size; 0 (nothing copied) when `out` is smaller. The one call that
/// copies a message of several blocks in this interface: the memory is the application's, and the copy is counted.
size_t linearize(const received_view& v, std::span<std::byte> out);

class batch_sender;

/// A message of one datagram or of several blocks, claimed and not yet committed. Move-only; destroyed uncommitted, what it
/// holds goes back. It keeps the memory of its context alive.
class message_claim
{
public:
    message_claim() = default;
    message_claim(message_claim&& other) noexcept;
    message_claim& operator=(message_claim&& other) noexcept;
    message_claim(const message_claim&) = delete;
    message_claim& operator=(const message_claim&) = delete;
    ~message_claim();

    /// The blocks, in index order: capacity() bytes each but the last. Valid while the handle lives.
    [[nodiscard]] std::span<const block_span> blocks() const { return spans_; }
    /// The bytes asked for.
    [[nodiscard]] uint64_t size() const { return size_; }
    /// False: empty, moved from, or committed.
    explicit operator bool() const { return peer_ != nullptr; }

private:
    friend class batch_sender;
    void release() noexcept;

    std::shared_ptr<void> instance_; ///< the context's memory
    std::shared_ptr<void> peer_;     ///< the peer's record: what it holds counts against its limit
    std::shared_ptr<void> list_;     ///< the blocks of a message of several; null for one datagram
    std::byte* slot_ = nullptr;      ///< the slot of a message of one datagram
    std::span<const block_span> spans_;
    block_span one_{};
    uint64_t size_ = 0;
};

struct claim_message_result
{
    send_status status = send_status::ok; ///< with no claim: why
    message_claim claim;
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

    /// Holds the blocks of a message of `bytes` (1 to the largest message) for the peer, all or none. `queue_full`: not
    /// enough free now, or the peer holds its limit of messages (nothing is kept); `message_too_large`: never admitted (above
    /// the largest message, or more blocks than one peer can ever hold); `empty_message` for 0.
    claim_message_result claim_message(uint64_t bytes);

    /// Sends the message of `c`, `bytes` of it (0: as claimed; else at most as claimed, and the blocks it does not need go
    /// back), and returns its id (`first`, `count` 1). Refused as claim() is; the claim stays held then.
    commit_result commit_message(message_claim& c, uint64_t bytes = 0);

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
