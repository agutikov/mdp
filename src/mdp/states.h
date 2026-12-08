#pragma once

// The states of the messages sent to one peer, for message_state(): one word for each of the last
// config::max_tracked_messages ids, read and changed without a lock.
//
// An id has its place by its remainder; the word holds the state and which turn of the places the id is of, so that a
// change meant for an id whose place has since been given to a newer one does nothing. Places are allocated in pages
// as the ids reach them.

#include "mdp/messages.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

namespace mdp {

class message_states_table
{
public:
    explicit message_states_table(size_t tracked) : tracked_(std::max<size_t>(1, tracked)) {}

    // The thread that gives the ids (one at a time): `id`, the next after the last, is queued.
    void queued(msg_id id)
    {
        const size_t place = place_of(id);
        const size_t index = place / page_places;
        directory* dir = directory_.load(std::memory_order_relaxed);
        if (dir == nullptr || index >= dir->size()) {
            dir = grow(dir, index);
        }
        page* p = (*dir)[index].load(std::memory_order_relaxed);
        if (p == nullptr) {
            pages_.push_back(std::make_unique<page>());
            p = pages_.back().get();
            (*dir)[index].store(p, std::memory_order_release);
        }
        (*p)[place % page_places].store(word_of(id, message_status::queued), std::memory_order_relaxed);
        last_.store(id, std::memory_order_release);
    }

    // Changes the state of `id` from `from` to `to`; nothing when it is in another state or no longer tracked.
    void change(msg_id id, message_status from, message_status to)
    {
        if (std::atomic<uint32_t>* word = find(id)) {
            uint32_t expected = word_of(id, from);
            word->compare_exchange_strong(expected, word_of(id, to), std::memory_order_release, std::memory_order_relaxed);
        }
    }

    [[nodiscard]] message_status get(msg_id id) const
    {
        const std::atomic<uint32_t>* word = find(id);
        if (word == nullptr) {
            return message_status::unknown;
        }
        const uint32_t value = word->load(std::memory_order_acquire);
        if (value >> status_bits != turn_of(id)) {
            return message_status::unknown; // the place was given to a newer id meanwhile
        }
        return static_cast<message_status>(value & status_mask);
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
    using page = std::array<std::atomic<uint32_t>, page_places>;
    using directory = std::vector<std::atomic<page*>>;

    [[nodiscard]] size_t place_of(msg_id id) const { return static_cast<size_t>((id - 1) % tracked_); }
    [[nodiscard]] uint32_t turn_of(msg_id id) const { return 1 + static_cast<uint32_t>(((id - 1) / tracked_) % turns); }
    [[nodiscard]] uint32_t word_of(msg_id id, message_status s) const
    {
        return (turn_of(id) << status_bits) | static_cast<uint32_t>(s);
    }

    [[nodiscard]] std::atomic<uint32_t>* find(msg_id id) const
    {
        const auto [first, last] = range();
        if (id < first || id > last) {
            return nullptr;
        }
        const size_t place = place_of(id);
        const directory* dir = directory_.load(std::memory_order_acquire);
        const size_t index = place / page_places;
        if (dir == nullptr || index >= dir->size()) {
            return nullptr;
        }
        page* p = (*dir)[index].load(std::memory_order_acquire);
        return p == nullptr ? nullptr : &(*p)[place % page_places];
    }

    // A directory twice as long; the old one stays, for a reader that has it.
    directory* grow(const directory* old, size_t index)
    {
        const size_t size = std::max(index + 1, old == nullptr ? size_t{ 1 } : 2 * old->size());
        auto made = std::make_unique<directory>(size);
        for (size_t i = 0; old != nullptr && i < old->size(); i++) {
            (*made)[i].store((*old)[i].load(std::memory_order_relaxed), std::memory_order_relaxed);
        }
        directories_.push_back(std::move(made));
        directory_.store(directories_.back().get(), std::memory_order_release);
        return directories_.back().get();
    }

    const size_t tracked_;
    std::atomic<msg_id> last_{ 0 };
    std::atomic<directory*> directory_{ nullptr };
    std::vector<std::unique_ptr<directory>> directories_; // the giving thread's
    std::vector<std::unique_ptr<page>> pages_;            // the giving thread's
};

} // namespace mdp
