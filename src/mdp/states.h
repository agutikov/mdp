#pragma once

// The states of the messages sent to one peer, for message_state(): a place for each of the last
// config::max_tracked_messages ids, read and changed without a lock.
//
// An id has its place by its remainder; what is kept there names which turn of the places an id is of, so that a change
// meant for an id whose place has since been given to a newer one says nothing about the newer one. Places are
// made in pages, all of them when the table is made.

#include "mdp/messages.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <memory_resource>
#include <new>
#include <utility>
#include <vector>

namespace mdp {

class message_states_table
{
public:
    // The pages come from `from`; throws what it throws when it has no room.
    message_states_table(size_t tracked, std::pmr::memory_resource* from) :
        tracked_(std::max<size_t>(1, tracked)), from_(from), pages_(from)
    {
        const size_t count = (tracked_ + page_places - 1) / page_places;
        pages_.reserve(count);
        for (size_t i = 0; i < count; i++) {
            void* const place = from->allocate(sizeof(page), alignof(page));
            pages_.push_back(new (place) page{}); // NOLINT(cppcoreguidelines-owning-memory): placed in the memory `from` lent;
                                                  // given back by the destructor
        }
    }

    message_states_table(const message_states_table&) = delete;
    message_states_table& operator=(const message_states_table&) = delete;
    message_states_table(message_states_table&&) = delete;
    message_states_table& operator=(message_states_table&&) = delete;
    ~message_states_table()
    {
        for (page* const p : pages_) {
            p->~page();
            from_->deallocate(p, sizeof(page), alignof(page));
        }
    }

    // Bytes of the pages and the directory of a table of `tracked` places.
    static constexpr size_t table_bytes(size_t tracked)
    {
        const size_t pages = (std::max<size_t>(1, tracked) + page_places - 1) / page_places;
        return (pages * sizeof(page)) + (pages * sizeof(page*));
    }

    // The thread that gives the ids (one at a time): `id`, the next after the last, is queued.
    void queued(msg_id id)
    {
        const size_t place = place_of(id);
        page* const p = pages_[place / page_places];
        p->given[place % page_places].store(turn_of(id), std::memory_order_relaxed);
        last_.store(id, std::memory_order_release);
    }

    // Changes the state of `id` from `from` to `to`; nothing when it is in another state or no longer tracked. The
    // callers take turns (the instance's engine lock).
    void change(msg_id id, message_status from, message_status to)
    {
        page* const p = find(id);
        if (p == nullptr) {
            return;
        }
        const size_t at = place_of(id) % page_places;
        if (p->given[at].load(std::memory_order_acquire) != turn_of(id)) {
            return; // the place was given to a newer id
        }
        // A newer id may take the place from here on: what is stored then names the older turn, and so says nothing of it.
        if (status_in(p->reached[at].load(std::memory_order_relaxed), id) == from) {
            p->reached[at].store(word_of(id, to), std::memory_order_release);
        }
    }

    [[nodiscard]] message_status get(msg_id id) const
    {
        const page* const p = find(id);
        if (p == nullptr) {
            return message_status::unknown;
        }
        const size_t at = place_of(id) % page_places;
        if (p->given[at].load(std::memory_order_acquire) != turn_of(id)) {
            return message_status::unknown; // the place was given to a newer id meanwhile
        }
        return status_in(p->reached[at].load(std::memory_order_acquire), id);
    }

    // The tracked ids: first to last, none when the first is above the last.
    [[nodiscard]] std::pair<msg_id, msg_id> range() const
    {
        const msg_id last = last_.load(std::memory_order_acquire);
        return { last > tracked_ ? last - tracked_ + 1 : 1, last };
    }

private:
    static constexpr size_t page_places = 1024;
    static constexpr uint32_t status_bits = 8;
    static constexpr uint32_t status_mask = (1U << status_bits) - 1;
    static constexpr uint32_t turns = (1U << (32 - status_bits)) - 1; // never 0: an empty word is of no turn
    // Two words a place, each with one writer, so that neither needs a read-modify-write: which round of the ids the
    // place was last given to (written by the thread that gives them), and the state an id reached after `queued`, with
    // its round (written under the engine lock).
    struct page
    {
        std::array<std::atomic<uint32_t>, page_places> given{};
        std::array<std::atomic<uint32_t>, page_places> reached{};
    };

    [[nodiscard]] size_t place_of(msg_id id) const { return static_cast<size_t>((id - 1) % tracked_); }
    [[nodiscard]] uint32_t turn_of(msg_id id) const { return 1 + static_cast<uint32_t>(((id - 1) / tracked_) % turns); }
    [[nodiscard]] uint32_t word_of(msg_id id, message_status s) const
    {
        return (turn_of(id) << status_bits) | static_cast<uint32_t>(s);
    }
    // What the second word says of `id`: queued when it is of another round.
    [[nodiscard]] message_status status_in(uint32_t word, msg_id id) const
    {
        return word >> status_bits == turn_of(id) ? static_cast<message_status>(word & status_mask) : message_status::queued;
    }

    // The page of a tracked id, or null.
    [[nodiscard]] page* find(msg_id id) const
    {
        const auto [first, last] = range();
        if (id < first || id > last) {
            return nullptr;
        }
        return pages_[place_of(id) / page_places];
    }

    const size_t tracked_;
    std::pmr::memory_resource* const from_;
    std::atomic<msg_id> last_{ 0 };
    std::pmr::vector<page*> pages_; // all made with the table: nothing is added after it
};

} // namespace mdp
