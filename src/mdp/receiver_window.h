#pragma once

// receiver_window: the reliable-delivery state of the data one instance receives
// from one peer. A pure state machine (see sender_window.h): time is an
// argument, the entries to send are returned.
//
//   pccmid        highest watermark the peer announced: ids up to it are settled
//   confirmed     ids accepted and confirmed (received entry) that pccmid has
//                 not passed yet; they also are the duplicate-detection set
//   delivered     delivered entries still being repeated (bounded retries)
//   refused       ids of new messages refused while the instance is closing, named in the
//                 closing notice (repeated with back-off) until the peer's watermark passes them
//   reassembly    messages larger than one block that are not complete: the
//                 buffer, the bitmap of the blocks present, and when the next
//                 progress report (blocks entry: the whole bitmap) is due
//
// A message that is complete becomes an ordinary `confirmed` id, so that
// everything after the last block is the path of a single-packet message.

#include "mdp/buffer.h"
#include "mdp/config.h"
#include "mdp/messages.h"
#include "sender_window.h"
#include "wire.h"

#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <span>
#include <tuple>
#include <vector>

namespace mdp {

// The memory of the messages being reassembled, shared by the windows of all
// peers of an instance: a reservation is made before anything is allocated.
class reassembly_budget
{
public:
    reassembly_budget(size_t max_bytes, size_t max_messages) : max_bytes_(max_bytes), max_messages_(max_messages) {}

    // One more message of `bytes`; false (nothing changes) when a limit would be exceeded.
    bool reserve(size_t bytes)
    {
        std::scoped_lock l(m_);
        if (messages_ >= max_messages_ || bytes > max_bytes_ - std::min(bytes_, max_bytes_)) {
            return false;
        }
        messages_++;
        bytes_ += bytes;
        return true;
    }
    void release(size_t bytes)
    {
        std::scoped_lock l(m_);
        messages_--;
        bytes_ -= bytes;
    }
    size_t bytes() const
    {
        std::scoped_lock l(m_);
        return bytes_;
    }
    size_t messages() const
    {
        std::scoped_lock l(m_);
        return messages_;
    }

private:
    mutable std::mutex m_;
    size_t bytes_ = 0;
    size_t messages_ = 0;
    const size_t max_bytes_;
    const size_t max_messages_;
};

class receiver_window
{
public:
    struct params
    {
        // A window built without a configuration takes the defaults of the keys.
        std::chrono::milliseconds delay = config{}.peer_heartbeat_delay; // base of the entry back-off; period of block reports
        uint32_t delivered_repeats = config{}.delivered_repeats;         // repeats of a delivered entry
        uint32_t max_backoff_doublings = config{}.max_backoff_doublings; // of that back-off
        // Reassembly.
        size_t block_size = config{}.block_size; // payload of a full datagram
        size_t max_message_size = config{}.message_size_limit();
        std::chrono::milliseconds reassembly_timeout = config{}.reassembly_timeout;
        // Null: a private one, as large as an instance with these two sizes gives its peers by default.
        std::shared_ptr<reassembly_budget> budget;
    };

    enum class verdict : uint8_t
    {
        fresh,     // not seen: queue it, then accept()
        duplicate, // seen, its confirmation is pending: drop, rearm()
        stale,     // settled at the sender (id <= pccmid): drop
    };

    // One block of a message larger than one block: `total` is the size of
    // the whole message, `data` the payload of the datagram (block_size bytes,
    // or the rest of the message for the last block).
    struct block_in
    {
        msg_id id = 0;
        uint32_t total = 0;
        uint32_t block = 0;
        std::span<const std::byte> data;
    };

    enum class block_verdict : uint8_t
    {
        accepted,          // stored (or a first block that started the message)
        completed,         // the last block: delivered, confirmed (a plain received entry is due)
        duplicate_block,   // the block was present: dropped, the report is repeated
        duplicate_message, // the message is complete already: dropped, its entry is re-armed
        stale,             // id <= pccmid
        oversized,         // size above the limit: dropped
        mismatch,          // size or block length differs from the earlier blocks or the size model: dropped
        limit,             // a reassembly limit would be exceeded: dropped unconfirmed
        queue_full,        // complete, but the delivery refused it: the block is not recorded
        refused, // a new message while closing (add_block with accept_new false): nothing stored; the caller refuse()s it
    };

    // The delivery of a complete message (the buffer is taken, i.e. moved from,
    // only when it returns true).
    using deliver_fn = std::function<bool(buffer&)>;

    struct entry_out
    {
        uint64_t word = 0;   // wire::make_entry
        bool repeat = false; // not the first send of this entry
        // Blocks entry (type wire::entry_blocks): the bitmap of all blocks.
        std::optional<buffer> bits = std::nullopt;

        [[nodiscard]] size_t words() const { return bits ? 1 + (bits->size() / wire::word_bytes) : 1; }
    };

    explicit receiver_window(params p);
    ~receiver_window();
    receiver_window(const receiver_window&) = delete;
    receiver_window& operator=(const receiver_window&) = delete;
    receiver_window(receiver_window&&) = delete;
    receiver_window& operator=(receiver_window&&) = delete;

    [[nodiscard]] verdict classify(msg_id id) const;

    // The message `id` (classified fresh) was queued for the application: its
    // received entry is due now.
    void accept(msg_id id, time_point now);

    // A duplicate arrived: its received entry is due now.
    void rearm(msg_id id, time_point now);

    // A block of a message larger than one datagram (see block_verdict). All
    // limits are checked before any memory is obtained.
    // With `accept_new` false a block of a message the window knows nothing about is `refused`.
    block_verdict add_block(const block_in& b, time_point now, const deliver_fn& deliver, bool accept_new = true);

    // The instance is closing and refuses the new message `id` (classified fresh, or `refused` by add_block):
    // its id is kept to be named in the closing notice, due now (again, when it was named before). False when
    // `max_refused` ids are kept already (the id is not recorded).
    bool refuse(msg_id id, time_point now, size_t max_refused);

    // Refused ids that are due, at most `max_ids`; schedules their next naming.
    std::vector<msg_id> poll_refused(time_point now, size_t max_ids);

    // The peer announced a watermark; older announcements (reordering) are
    // ignored. Incomplete messages up to it are released (the sender gave up).
    void on_watermark(uint64_t w);

    // The peer started a new run: everything known about the old one is dropped
    // (watermark, confirmed and delivered entries, partial reassemblies, whose
    // memory returns to the budget).
    void reset();

    // The application took message `id`: its delivered entry is due now.
    void on_delivered(msg_id id, time_point now);

    // Releases the incomplete messages that got no new block for the reassembly
    // timeout; returns how many.
    size_t expire(time_point now);

    // Entries that are due, in at most `max_words` words (a single entry is one
    // word, a blocks entry 1 + the bitmap words; an entry is never split, so a
    // blocks entry that does not fit waits for the next call), each returned
    // once per call; schedules their next send.
    std::vector<entry_out> poll(time_point now, size_t max_words);

    [[nodiscard]] uint64_t pccmid() const { return pccmid_; }
    [[nodiscard]] size_t confirmed() const { return confirmed_.size(); }
    [[nodiscard]] size_t delivered() const { return delivered_.size(); }
    [[nodiscard]] size_t refused() const { return refused_.size(); }
    [[nodiscard]] size_t incomplete() const { return rasm_.size(); }
    [[nodiscard]] size_t reassembly_bytes() const { return rasm_bytes_; }
    // Entries not yet sent for the first time.
    [[nodiscard]] size_t unsent() const { return unsent_; }
    [[nodiscard]] bool empty() const { return confirmed_.empty() && delivered_.empty() && rasm_.empty() && refused_.empty(); }

private:
    struct rec
    {
        uint32_t sends = 0;
        time_point due;
    };
    // (due, type, id)
    using key = std::tuple<time_point, uint8_t, msg_id>;

    struct reassembly
    {
        uint32_t total = 0;
        uint32_t count = 0;
        uint32_t have = 0;
        buffer data;
        buffer bits;
        size_t cost = 0;
        time_point last_progress;
        // Progress report: due time while dirty; `next_report` = earliest start.
        bool dirty = false;
        time_point report_due;
        time_point next_report;
    };

    params params_;
    std::shared_ptr<reassembly_budget> budget_;
    uint64_t pccmid_ = 0;
    std::map<msg_id, rec> confirmed_;
    std::map<msg_id, rec> delivered_;
    std::map<msg_id, rec> refused_;
    std::set<std::pair<time_point, msg_id>> refused_by_due_;
    std::set<key> by_due_;
    size_t unsent_ = 0;
    std::map<msg_id, reassembly> rasm_;
    std::set<std::pair<time_point, msg_id>> expiry_;
    std::set<std::pair<time_point, msg_id>> report_due_;
    size_t rasm_bytes_ = 0;

    void set_due(std::map<msg_id, rec>& m, uint8_t type, msg_id id, time_point due);
    void mark_dirty(msg_id id, reassembly& r, time_point now);
    void touch(msg_id id, reassembly& r, time_point now);
    void drop(std::map<msg_id, reassembly>::iterator it);
};

} // namespace mdp
