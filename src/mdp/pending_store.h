#pragma once

// The records of the messages a sender window waits for, in two forms with the same members (the build option
// sender_window chooses the one a context uses; both are compiled, and held to each other by tests/test_sender_window.cc).
// A store finds a record by its id, knows the oldest id, visits the records oldest first, and keeps the order of the
// deadlines of the messages of one datagram: earliest deadline first, of equal ones the smaller id.
//
//   pending_map    an ordered map by id and an ordered set by (deadline, id)
//   pending_ring   records in a ring indexed by id, linked in id order and into lists by how often they were sent
//
// Ids are added in increasing order and are never 0. A reference to a record holds until the next add() or erase().

#include "mdp/buffer.h"
#include "mdp/messages.h"
#include "memory.h"

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <memory_resource>
#include <optional>
#include <set>
#include <span>
#include <utility>
#include <vector>

namespace mdp {

using time_point = std::chrono::steady_clock::time_point;

// State of a message sent as blocks.
struct sender_block_state
{
    uint32_t count = 0;
    uint32_t next_new = 0; // blocks below it were transmitted at least once
    uint32_t confirmed = 0;
    uint32_t retries = 0; // blocks sent again, all blocks together
    buffer bits;          // confirmed blocks, bit i of byte j = block 8j + i
    std::pmr::vector<uint32_t> attempts;
    std::pmr::vector<time_point> deadline;
    // Early retransmission (sender_window::params::early_distance): the highest block confirmed, the first block not yet
    // looked at, and the blocks that were sent again before their timer.
    uint32_t highest = 0;
    uint32_t early_next = 0;
    std::pmr::vector<bool> early;

    std::pmr::memory_resource* from; // where this record and its arrays are kept: the owner gives it back there

    explicit sender_block_state(std::pmr::memory_resource* where = std::pmr::get_default_resource()) :
        attempts(where), deadline(where), early(where), from(where)
    {
    }
};

// Gives a block record back to the resource it was made in. The resource is in the record, not in the pointer: a window's
// entry stays as small as it was (a record of the ring is two cache lines).
struct block_state_deleter
{
    void operator()(sender_block_state* p) const
    {
        std::pmr::memory_resource* const where = p->from;
        p->~sender_block_state();
        where->deallocate(p, sizeof(sender_block_state), alignof(sender_block_state));
    }
};
using block_state_ptr = std::unique_ptr<sender_block_state, block_state_deleter>;
static_assert(sizeof(block_state_ptr) == sizeof(void*));

// What the window keeps of one message it waits for.
struct sender_entry
{
    std::span<const std::byte> bytes;    // the payload
    std::shared_ptr<const buffer> owner; // keeps `bytes` alive; null: the caller lends them until the message ends
    uint32_t attempts = 0;
    time_point deadline;
    time_point queued_at, first_tx;
    bool retried = false;   // a datagram of it was sent again and it is counted as retried
    bool early = false;     // a message of one datagram that was sent again before its timer
    bool batch = false;     // committed by a batch_sender: its end is reported to it
    block_state_ptr blocks; // null for a single-packet message
};

// The earliest deadline of a message of one datagram, and its id.
using sender_due = std::optional<std::pair<time_point, msg_id>>;

class pending_map
{
public:
    pending_map(size_t /*id_span*/, const window_memory& memory) : pending_(memory.nodes), by_deadline_(memory.nodes) {}

    [[nodiscard]] sender_entry* find(msg_id id)
    {
        const auto it = pending_.find(id);
        return it == pending_.end() ? nullptr : &it->second;
    }
    [[nodiscard]] const sender_entry* find(msg_id id) const
    {
        const auto it = pending_.find(id);
        return it == pending_.end() ? nullptr : &it->second;
    }
    void add(msg_id id, sender_entry&& e) { pending_.emplace(id, std::move(e)); }
    void erase(msg_id id) { pending_.erase(id); } // its deadline was disarmed before
    [[nodiscard]] size_t size() const { return pending_.size(); }
    [[nodiscard]] msg_id oldest() const { return pending_.begin()->first; } // not empty
    void clear()
    {
        pending_.clear();
        by_deadline_.clear();
    }

    template<class F>
    void for_each(F f) const
    {
        for (const auto& [id, e] : pending_) {
            f(id, e);
        }
    }

    // Takes the message of one datagram into the order of the deadlines, with the deadline it has now.
    void arm(msg_id id, const sender_entry& e) { by_deadline_.insert({ e.deadline, id }); }
    void disarm(msg_id id, const sender_entry& e) { by_deadline_.erase({ e.deadline, id }); }
    [[nodiscard]] sender_due earliest() const
    {
        return by_deadline_.empty() ? sender_due{} : sender_due{ *by_deadline_.begin() };
    }

private:
    std::pmr::map<msg_id, sender_entry> pending_;
    std::pmr::set<std::pair<time_point, msg_id>> by_deadline_;
};

// A record sits in the slot id mod the ring's size, which grows by doubling with the span from the oldest id to the
// newest, up to the span a window may have (`id_span`, rounded up to a power of two); it does not shrink. A record whose
// slot is taken at that size is kept in a map beside the ring: a window used beyond its span costs time, not memory.
// The links between records are ids, so that growing the ring moves records without touching them. The deadlines are
// lists by how often a message was sent (the waits of one list are equal, so a record almost always joins at the end).
class pending_ring
{
public:
    // With `memory.eager` the ring is made at once at the most it will have: it never grows after that.
    pending_ring(size_t id_span, const window_memory& memory) :
        most_(std::bit_ceil(std::max(id_span, first_ring))), ring_(memory.nodes), far_(memory.nodes)
    {
        if (memory.eager) {
            grow(most_);
        }
    }

    // Bytes of the ring of a window of `span` ids (the span rounded up to a power of two).
    static constexpr size_t ring_bytes(size_t span) { return std::bit_ceil(std::max(span, first_ring)) * sizeof(record); }

    [[nodiscard]] sender_entry* find(msg_id id)
    {
        record* r = at(id);
        return r == nullptr ? nullptr : &r->e;
    }
    [[nodiscard]] const sender_entry* find(msg_id id) const
    {
        const record* r = at(id);
        return r == nullptr ? nullptr : &r->e;
    }

    void add(msg_id id, sender_entry&& e)
    {
        const size_t span = size_ == 0 ? 1 : static_cast<size_t>(id - oldest_) + 1;
        if (ring_.empty() || (span > ring_.size() && ring_.size() < most_)) {
            grow(std::min(std::bit_ceil(std::max(span, first_ring)), most_));
        }
        record& slot = ring_[id & (ring_.size() - 1)];
        record& r = slot.id == 0 ? slot : far_[id];
        r.id = id;
        r.e = std::move(e);
        r.older = newest_;
        if (newest_ != 0) {
            at(newest_)->newer = id;
        } else {
            oldest_ = id;
        }
        newest_ = id;
        size_++;
    }

    void erase(msg_id id)
    {
        record* r = at(id);
        if (r == nullptr) {
            return;
        }
        (r->older != 0 ? at(r->older)->newer : oldest_) = r->newer;
        (r->newer != 0 ? at(r->newer)->older : newest_) = r->older;
        release(*r);
        size_--;
    }

    [[nodiscard]] size_t size() const { return size_; }
    [[nodiscard]] msg_id oldest() const { return oldest_; }

    void clear()
    {
        for (msg_id id = oldest_; id != 0;) {
            record* r = at(id);
            id = r->newer;
            release(*r);
        }
        oldest_ = 0;
        newest_ = 0;
        size_ = 0;
        head_.fill(0);
        tail_.fill(0);
        occupied_ = 0;
    }

    template<class F>
    void for_each(F f) const
    {
        for (msg_id id = oldest_; id != 0;) {
            const record* r = at(id);
            f(id, r->e);
            id = r->newer;
        }
    }

    void arm(msg_id id, const sender_entry& e)
    {
        record& r = *at(id);
        const auto k = static_cast<uint8_t>(std::min<uint32_t>(e.attempts, due_lists - 1));
        msg_id before = tail_[k]; // the record this one follows
        while (before != 0 && std::pair{ at(before)->e.deadline, before } > std::pair{ e.deadline, id }) {
            before = at(before)->due_prev;
        }
        r.list = k;
        r.due_prev = before;
        r.due_next = before != 0 ? at(before)->due_next : head_[k];
        (before != 0 ? at(before)->due_next : head_[k]) = id;
        (r.due_next != 0 ? at(r.due_next)->due_prev : tail_[k]) = id;
        occupied_ |= 1U << k;
    }

    void disarm(msg_id id, const sender_entry& /*e*/)
    {
        record& r = *at(id);
        const uint8_t k = r.list;
        if (k == unarmed) {
            return;
        }
        (r.due_prev != 0 ? at(r.due_prev)->due_next : head_[k]) = r.due_next;
        (r.due_next != 0 ? at(r.due_next)->due_prev : tail_[k]) = r.due_prev;
        if (head_[k] == 0) {
            occupied_ &= ~(1U << k);
        }
        r.list = unarmed;
    }

    [[nodiscard]] sender_due earliest() const
    {
        sender_due first;
        for (uint32_t left = occupied_; left != 0; left &= left - 1) {
            const msg_id id = head_[static_cast<size_t>(std::countr_zero(left))];
            const std::pair due{ at(id)->e.deadline, id };
            if (!first || due < *first) {
                first = due;
            }
        }
        return first;
    }

private:
    static constexpr size_t first_ring = 64;  // slots of a window's first ring
    static constexpr size_t due_lists = 17;   // sent 0 to 15 times, and more often
    static constexpr uint8_t unarmed = 0xFFU; // record::list of a record in no deadline list

    struct record
    {
        msg_id id = 0; // 0: the slot is free
        msg_id older = 0;
        msg_id newer = 0; // the records in id order (0: none)
        msg_id due_prev = 0;
        msg_id due_next = 0; // its neighbours in the deadline list `list`
        uint8_t list = unarmed;
        sender_entry e;
    };

    [[nodiscard]] const record* at(msg_id id) const
    {
        if (!ring_.empty()) {
            const record& r = ring_[id & (ring_.size() - 1)];
            if (r.id == id) {
                return id == 0 ? nullptr : &r;
            }
        }
        if (far_.empty()) {
            return nullptr;
        }
        const auto it = far_.find(id);
        return it == far_.end() ? nullptr : &it->second;
    }
    [[nodiscard]] record* at(msg_id id)
    {
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-const-cast): the const member only finds the record
        return const_cast<record*>(std::as_const(*this).at(id));
    }

    // Frees the record's slot, and what it holds.
    void release(record& r)
    {
        const msg_id id = r.id;
        if (!far_.empty() && far_.erase(id) != 0) {
            return;
        }
        r = record{};
    }

    // Records in different slots stay in different slots of a ring twice the size or more.
    void grow(size_t slots)
    {
        if (slots <= ring_.size()) {
            return;
        }
        std::pmr::vector<record> bigger(slots, ring_.get_allocator());
        for (record& r : ring_) {
            if (r.id != 0) {
                bigger[r.id & (slots - 1)] = std::move(r);
            }
        }
        ring_.swap(bigger);
    }

    size_t most_;
    std::pmr::vector<record> ring_;
    std::pmr::map<msg_id, record> far_;
    msg_id oldest_ = 0;
    msg_id newest_ = 0;
    size_t size_ = 0;
    std::array<msg_id, due_lists> head_{};
    std::array<msg_id, due_lists> tail_{};
    uint32_t occupied_ = 0; // bit k: deadline list k is not empty
};

} // namespace mdp
