#pragma once

// receiver_window: the reliable-delivery state of the data one instance receives
// from one peer. A pure state machine (see sender_window.h): time is an
// argument, the entries to send are returned.
//
//   pccmid        highest watermark the peer announced: ids up to it are settled
//   confirmed     ids accepted and confirmed (the one entry of a message) that pccmid has
//                 not passed yet; they also are the duplicate-detection set. A record per id in a
//                 ring indexed by the id, the ids that are due in lists linked through the records
//                 (one list of the entries due at the moment they were armed, one per number of sends:
//                 within a list the due times grow, so the next entry due is at the front of a list)
//   refused       ids of new messages refused while the instance is closing, named in the
//                 closing notice (repeated with back-off) until the peer's watermark passes them
//   reassembly    messages larger than one block that are not complete: the
//                 buffer, the bitmap of the blocks present, and when the next
//                 progress report (blocks entry: the whole bitmap) is due
//
// A message that is complete becomes an ordinary `confirmed` id, so that
// everything after the last block is the path of a single-packet message.

#include "function_ref.h"
#include "mdp/buffer.h"
#include "mdp/config.h"
#include "mdp/messages.h"
#include "memory.h"
#include "sender_window.h"
#include "wire.h"

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <memory_resource>
#include <mutex>
#include <optional>
#include <set>
#include <span>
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
        std::chrono::milliseconds delay = config{}.peer_heartbeat_delay; // of refused ids' back-off; period of block reports
        std::chrono::milliseconds repeat_delay = config{}.confirmation_repeat_base(); // base of the entry back-off
        uint32_t max_backoff_doublings = config{}.max_backoff_doublings;              // of that back-off
        // Largest span of ids between the watermark and an id the window keeps a record of in its ring; a record of an
        // id beyond it is kept apart (a peer that does not keep to the span of its own queue costs time, not memory).
        size_t id_span = config{}.max_enqueued_packets;
        // Reassembly.
        size_t block_size = config{}.block_size; // payload of a full datagram
        size_t max_message_size = config{}.message_size_limit();
        std::chrono::milliseconds reassembly_timeout = config{}.reassembly_timeout;
        // A progress report goes at once after this many new blocks of a message; 0: by `delay` only.
        size_t report_blocks = config{}.blocks_per_progress_report;
        // Null: a private one, as large as an instance with these two sizes gives its peers by default.
        std::shared_ptr<reassembly_budget> budget;
        // Where the payload of the datagrams is placed (the bytes counted here are copies of the library's, statistics
        // `copies`); null: not counted.
        std::atomic<uint64_t>* placed_bytes = nullptr;
        // Where the window's memory comes from. With `memory.eager` the ring is made at once with `id_span` places (a
        // power of two), and a message with an id beyond it is `beyond`: dropped unconfirmed, for its sender to repeat.
        window_memory memory;
    };

    enum class verdict : uint8_t
    {
        fresh,     // not seen: queue it, then accept()
        duplicate, // seen, its confirmation is pending: drop, rearm()
        stale,     // settled at the sender (id <= pccmid): drop
        beyond,    // above the watermark by more than the ring holds (an eager window): drop unconfirmed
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
        completed,         // the last block: queued for the application, confirmed (the plain entry is due)
        duplicate_block,   // the block was present: dropped, the report is repeated
        duplicate_message, // the message is complete already: dropped, its entry is re-armed
        stale,             // id <= pccmid
        beyond,            // above the watermark by more than the ring holds (an eager window): dropped unconfirmed
        oversized,         // size above the limit: dropped
        mismatch,          // size or block length differs from the earlier blocks or the size model: dropped
        limit,             // a reassembly limit would be exceeded: dropped unconfirmed
        queue_full,        // complete, but the delivery refused it: the block is not recorded
        refused, // a new message while closing (add_block with accept_new false): nothing stored; the caller refuse()s it
    };

    // The blocks of a message being reassembled or complete: `count` of them, in index order, in the memory of the window's
    // block source; `blocks` is an array made in the window's records. Whoever takes a complete message takes both.
    struct block_table
    {
        std::byte** blocks = nullptr;
        uint32_t count = 0;
        uint32_t total = 0; // bytes of the message
    };

    // The delivery of a complete message (the table is taken, i.e. `blocks` set to null, only when it returns true).
    using deliver_fn = function_ref<bool(block_table&)>;

    struct entry_out
    {
        uint64_t word = 0;   // wire::make_entry
        bool repeat = false; // not the first send of this entry
        // Blocks entry (type wire::entry_blocks): the bitmap of all blocks, in the window's own memory until its next call;
        // empty for a one-word entry.
        std::span<const std::byte> bits;

        [[nodiscard]] size_t words() const { return bits.empty() ? 1 : 1 + (bits.size() / wire::word_bytes); }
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

    // Refused ids that are due, at most `max_ids`; schedules their next naming. They are put into `out`, in place of what
    // it holds: a caller that keeps it allocates nothing once it has grown.
    void poll_refused(time_point now, size_t max_ids, std::vector<msg_id>& out);

    // The peer announced a watermark; older announcements (reordering) are
    // ignored. Incomplete messages up to it are released (the sender gave up).
    void on_watermark(uint64_t w);

    // The peer started a new run: everything known about the old one is dropped
    // (watermark, confirmed entries, partial reassemblies, whose
    // memory returns to the budget).
    void reset();

    // Releases the incomplete messages that got no new block for the reassembly
    // timeout; returns how many.
    size_t expire(time_point now);

    // Entries that are due, in at most `max_words` words (a single entry is one
    // word, a blocks entry 1 + the bitmap words; an entry is never split, so a
    // blocks entry that does not fit waits for the next call), each returned
    // once per call; schedules their next send. With `words` false the one-word entries (messages received) stay where
    // they are, due as before, and only the progress reports are returned (config::confirmation_hold_percent). The first
    // form puts them into `out` as poll_refused() does, the second returns them.
    void poll(time_point now, size_t max_words, bool words, std::vector<entry_out>& out);
    std::vector<entry_out> poll(time_point now, size_t max_words, bool words = true)
    {
        std::vector<entry_out> out;
        poll(now, max_words, words, out);
        return out;
    }

    [[nodiscard]] uint64_t pccmid() const { return pccmid_; }
    [[nodiscard]] size_t confirmed() const { return confirmed_count_; }
    [[nodiscard]] size_t refused() const { return refused_.size(); }
    [[nodiscard]] size_t incomplete() const { return rasm_.size(); }
    [[nodiscard]] size_t reassembly_bytes() const { return rasm_bytes_; }
    // Entries not yet sent for the first time.
    [[nodiscard]] size_t unsent() const { return unsent_; }
    [[nodiscard]] bool empty() const { return confirmed_count_ == 0 && rasm_.empty() && refused_.empty(); }
    // Bytes of the records of the confirmed ids: the ring, and the records kept apart.
    // Bytes of the ring of a window of `span` ids (the span rounded up to a power of two).
    static constexpr size_t ring_bytes(size_t span) { return std::bit_ceil(std::max(span, first_ring)) * sizeof(record); }
    [[nodiscard]] size_t record_bytes() const { return (ring_.size() * sizeof(record)) + (far_.size() * sizeof(far_node)); }

private:
    struct rec
    {
        uint32_t sends = 0;
        time_point due;
    };

    // The lists: 0 is the entries armed to be due at once (accepted, or a duplicate arrived), 1 + k the entries sent k times
    // (k = max_backoff_doublings or more: the last), whose wait is the same for all of them.
    static constexpr size_t lists = 1 + 1 + 16;
    static constexpr uint32_t no_list = ~0U;
    static constexpr size_t first_ring = 64; // records of the ring at the first id; it doubles up to params.id_span

    // The record of a confirmed id; id 0 is a free slot of the ring (ids start at 1).
    struct record
    {
        msg_id id = 0;
        time_point due;
        uint32_t sends = 0;
        uint32_t list = no_list; // the list it is linked in
        msg_id prev = 0;         // neighbours in that list (ids; 0: none)
        msg_id next = 0;
    };
    // A list of records in the order of (due, id), by the ids of its two ends.
    struct list
    {
        msg_id head = 0;
        msg_id tail = 0;
    };
    using far_node = std::pair<const msg_id, record>;

    struct reassembly
    {
        uint32_t total = 0;
        uint32_t count = 0;
        uint32_t have = 0;
        std::byte** table = nullptr; // `count` blocks of the block source, taken at the first block, in index order
        buffer bits;
        size_t cost = 0;
        time_point last_progress;
        // Progress report: due time while dirty; `next_report` = earliest start.
        bool dirty = false;
        time_point report_due;
        time_point next_report;
        uint32_t unreported = 0; // new blocks since the last report (params::report_blocks)
    };

    params params_;
    std::unique_ptr<block_source> own_blocks_; // a window with none given makes blocks from the heap
    block_source* blocks_;
    std::atomic<uint64_t> placed_local_{ 0 };
    std::atomic<uint64_t>* placed_;
    std::shared_ptr<reassembly_budget> budget_;
    uint64_t pccmid_ = 0;
    std::pmr::vector<record> ring_;     // the record of id i is ring_[i & (size - 1)] while i - pccmid_ <= size
    std::pmr::map<msg_id, record> far_; // records of ids beyond the span of the ring
    std::array<list, lists> due_lists_{};
    uint32_t nonempty_ = 0; // bit l: due_lists_[l] is not empty
    size_t confirmed_count_ = 0;
    std::pmr::map<msg_id, rec> refused_;
    std::pmr::set<std::pair<time_point, msg_id>> refused_by_due_;
    size_t unsent_ = 0;
    std::pmr::map<msg_id, reassembly> rasm_;
    std::pmr::set<std::pair<time_point, msg_id>> expiry_;
    std::pmr::set<std::pair<time_point, msg_id>> report_due_;
    size_t rasm_bytes_ = 0;

    block_verdict start_reassembly(const block_in& b, time_point now, std::pmr::map<msg_id, reassembly>::iterator& it);
    void set_due(msg_id id, time_point due);
    [[nodiscard]] record* find(msg_id id);
    [[nodiscard]] const record* find(msg_id id) const;
    record& create(msg_id id);
    void grow(size_t size);
    void link(size_t l, record& r);
    void unlink(record& r);
    void erase(record& r);
    static size_t list_of(uint32_t sends, uint32_t doublings);
    void mark_dirty(msg_id id, reassembly& r, time_point now);
    void touch(msg_id id, reassembly& r, time_point now);
    void drop(std::pmr::map<msg_id, reassembly>::iterator it);
    // Whether `id` is above what the ring holds, for a window that never makes it larger.
    [[nodiscard]] bool beyond(msg_id id) const { return params_.memory.eager && id - pccmid_ > ring_.size(); }
};

} // namespace mdp
