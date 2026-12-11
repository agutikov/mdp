#pragma once

/*
 * The batch calls: many messages to a call, written and read in the library's own memory.
 *
 *   sending     context::open_sender(peer) gives a batch_sender: claim() slots, write the messages into them,
 *               commit() them, learn from completed() how they ended. A message of several blocks goes through
 *               claim_message() and commit_message().
 *   receiving   context::open_receiver() gives the batch_receiver: take() views of received messages, read them,
 *               release() them in the order they were taken.
 *
 * One object is used by one thread at a time. It keeps the memory of its context alive and may be destroyed after it.
 * docs/api.md, "The batch calls", describes the behaviour.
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

    /// Holds up to `want` free slots and returns them, oldest first; those claimed before and not committed are among
    /// them. A slot held counts against config::max_enqueued_messages.
    claim_result claim(size_t want);

    /// Sends the first `n` slots held. Stops before one whose size is 0 (empty_message) or above capacity()
    /// (message_too_large): it and those after it stay held. A committed slot is the library's again.
    commit_result commit(size_t n);

    /// Holds the blocks of a message of `bytes` (1 to the largest message) for the peer, all or none. `queue_full`: not
    /// enough free now, or the peer holds its limit of messages (nothing is kept); `message_too_large`: never admitted (above
    /// the largest message, or more blocks than one peer can ever hold); `empty_message` for 0.
    claim_message_result claim_message(uint64_t bytes);

    /// Sends the message of `c`, `bytes` of it (0: as claimed; else at most as claimed, and the blocks it does not need go
    /// back), and returns its id (`first`, `count` 1). Refused as claim() is; the claim stays held then. The blocks of a
    /// committed message are the library's.
    commit_result commit_message(message_claim& c, uint64_t bytes = 0);

    /// Writes into `out` how committed messages ended and returns the number of ranges. With a timeout it waits for the
    /// first; it returns at once when no committed message awaits an outcome. The outcomes of committed messages come only
    /// here, never as events of context::poll_events().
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
