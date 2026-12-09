#pragma once

// Where the payload of a message of one datagram waits: a message slot while it is to be sent or confirmed, a delivery
// block while the application has not taken it. Both are made once, with the instance (memory_plan.h), and used again.

#include "memory.h"
#include "queue.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory_resource>
#include <mutex>
#include <utility>
#include <vector>

namespace mdp {

namespace payload_memory {

inline constexpr size_t line = 64; // slots and blocks start on one

constexpr size_t on_lines(size_t bytes)
{
    return (bytes + line - 1) / line * line;
}

} // namespace payload_memory

// The message slots of the instance, all peers: `count` places of `stride` bytes in a span, and the list of those that are
// free (the last one freed is the next taken). A peer draws slots a few at a time; of the slots it holds, the first
// `guaranteed` are always there for it, the ones beyond come from what the guarantees of all peers leave (`shared`), first
// come, first served.
class slot_pool
{
public:
    // Slots drawn at a time.
    static constexpr size_t batch = 64;

    // `base` has room for count * stride bytes and `list` for count pointers; `peers` peers have `guaranteed` each.
    slot_pool(std::byte* base, std::byte** list, size_t stride, size_t count, size_t peers, size_t guaranteed) :
        stride_(stride), count_(count), list_(list), left_(count), guaranteed_(guaranteed),
        shared_(count - std::min(count, peers * guaranteed))
    {
        for (size_t i = 0; i < count; i++) {
            list_[i] = base + ((count - 1 - i) * stride) + head_room;
        }
    }

    // The bytes in front of a slot's payload: the header of its datagrams is written into the end of them.
    static constexpr size_t head_room = payload_memory::line;

    // Up to `want` slots into `out` for a peer that holds `have`; how many.
    size_t draw(std::byte** out, size_t want, size_t have)
    {
        const std::scoped_lock lock(m_);
        const size_t guaranteed = have < guaranteed_ ? std::min(want, guaranteed_ - have) : 0;
        const size_t shared = std::min(want - guaranteed, shared_ - shared_used_);
        const size_t n = std::min(guaranteed + shared, left_);
        for (size_t i = 0; i < n; i++) {
            out[i] = list_[--left_];
        }
        shared_used_ += n - std::min(n, guaranteed);
        used_ += n;
        high_ = std::max(high_, used_);
        if (n < want) {
            refused_++;
        }
        return n;
    }

    // `n` slots back from a peer that held `have` of them, to be drawn again.
    void give(std::byte* const* slots, size_t n, size_t have)
    {
        const std::scoped_lock lock(m_);
        for (size_t i = 0; i < n; i++) {
            list_[left_++] = slots[i];
        }
        const size_t above_before = have > guaranteed_ ? have - guaranteed_ : 0;
        const size_t above_after = have - n > guaranteed_ ? have - n - guaranteed_ : 0;
        shared_used_ -= above_before - above_after;
        used_ -= n;
    }

    [[nodiscard]] size_t count() const { return count_; }
    [[nodiscard]] size_t used() const
    {
        const std::scoped_lock lock(m_);
        return used_;
    }
    [[nodiscard]] size_t high_water() const
    {
        const std::scoped_lock lock(m_);
        return high_;
    }
    // Draws that got fewer slots than asked.
    [[nodiscard]] uint64_t refusals() const
    {
        const std::scoped_lock lock(m_);
        return refused_;
    }

private:
    const size_t stride_;
    const size_t count_;
    std::byte** const list_;
    mutable std::mutex m_;
    size_t left_;
    const size_t guaranteed_;
    const size_t shared_;
    size_t shared_used_ = 0;
    size_t used_ = 0;
    size_t high_ = 0;
    uint64_t refused_ = 0;
};

// The slots of one peer, at most `most`. A slot is head room, where the header of its datagrams is written, and then
// the payload: what the kernel is handed is one run of bytes. The thread that queues a message (one at a time, holding
// the peer's producer lock) takes a slot; whoever holds the engine lock gives it back when the message has ended.
class message_slots
{
public:
    static constexpr size_t head_room = slot_pool::head_room;

    // The lists are made from `from`: a peer's part of the region.
    message_slots(slot_pool& pool, size_t most, std::pmr::memory_resource* from) :
        pool_(pool), most_(most), free_(from, most), fresh_(from), returned_(from), aside_(from)
    {
        fresh_.reserve(slot_pool::batch);
        returned_.reserve(most);
        aside_.reserve(most);
    }
    message_slots(const message_slots&) = delete;
    message_slots& operator=(const message_slots&) = delete;
    message_slots(message_slots&&) = delete;
    message_slots& operator=(message_slots&&) = delete;

    // The slots go back to the pool: the peer is gone and nothing of it is queued.
    ~message_slots()
    {
        std::array<std::byte*, slot_pool::batch> out{};
        size_t n = 0;
        size_t have = made_;
        const auto flush = [&] {
            pool_.give(out.data(), n, have);
            have -= n;
            n = 0;
        };
        const auto add = [&](std::byte* slot) {
            out[n++] = slot;
            if (n == out.size()) {
                flush();
            }
        };
        while (std::byte* const* slot = free_.front()) {
            add(*slot);
            free_.pop();
        }
        for (std::byte* const slot : returned_) {
            add(slot);
        }
        for (std::byte* const slot : aside_) {
            add(slot);
        }
        for (std::byte* const slot : fresh_) {
            add(slot);
        }
        flush();
    }

    // The producer: the payload area of a free slot, or null when `most` are out or the pool has no more for this peer.
    std::byte* take()
    {
        if (std::byte* const* back = free_.front()) {
            std::byte* const slot = *back;
            free_.pop();
            return slot;
        }
        if (!returned_.empty()) {
            std::byte* const slot = returned_.back();
            returned_.pop_back();
            return slot;
        }
        if (fresh_.empty() && !refill()) {
            return nullptr;
        }
        std::byte* const slot = fresh_.back();
        fresh_.pop_back();
        return slot;
    }

    // The producer: a slot it took and put no message into.
    void put_back(std::byte* slot) { returned_.push_back(slot); }

    // The engine's side: the message in `slot` has ended. While datagrams of a round point into slots of this peer
    // (hold()), the slot is put aside: nothing may be written into it before the kernel has read it.
    void give(std::byte* slot)
    {
        if (held_) {
            aside_.push_back(slot);
        } else {
            [[maybe_unused]] const bool pushed = free_.push(slot); // at most `most` are out: there is room
        }
    }

    // Datagrams of the round point into slots: the caller lets go after the round.
    void hold() { held_ = true; }

    // The datagrams of the round are with the kernel.
    void let_go()
    {
        held_ = false;
        for (std::byte* const slot : aside_) {
            [[maybe_unused]] const bool pushed = free_.push(slot);
        }
        aside_.clear();
    }

private:
    // The producer: more slots from the pool, a batch at most, never beyond `most`.
    bool refill()
    {
        const size_t want = std::min(slot_pool::batch, most_ - made_);
        std::array<std::byte*, slot_pool::batch> got{};
        const size_t n = want == 0 ? 0 : pool_.draw(got.data(), want, made_);
        fresh_.insert(fresh_.end(), got.begin(), got.begin() + static_cast<std::ptrdiff_t>(n));
        made_ += n;
        return n != 0;
    }

    slot_pool& pool_;
    const size_t most_;
    // The producer's.
    size_t made_ = 0;
    // From the engine's side to the producer.
    spsc_ring<std::byte*> free_;
    // The producer's: drawn and not yet used; taken and given back unused.
    std::pmr::vector<std::byte*> fresh_;
    std::pmr::vector<std::byte*> returned_;
    // The engine's side.
    std::pmr::vector<std::byte*> aside_;
    bool held_ = false;
};

// The blocks of the delivery queue: messages of one datagram, packed in the order they arrive into chunks that hold
// `blocks_per_chunk` full ones. The queue is consumed in that order, so a chunk is free once a block of the next one
// has been read. Whoever holds the engine lock places; the consumers, one at a time, report what they have read. The
// chunks are made once.
class delivery_blocks
{
public:
    static constexpr size_t blocks_per_chunk = 64;

    // `chunks` chunks of blocks_per_chunk blocks of `payload_bytes` each, in a span of `base`.
    delivery_blocks(std::byte* base, size_t chunks, size_t payload_bytes, std::pmr::memory_resource* from) :
        chunk_bytes_(blocks_per_chunk * payload_memory::on_lines(payload_bytes)), unused_(from), free_(from, chunks)
    {
        unused_.reserve(chunks);
        for (size_t i = chunks; i > 0; i--) {
            unused_.push_back(base + ((i - 1) * chunk_bytes_));
        }
    }

    struct block
    {
        std::byte* data = nullptr;  // null: no chunk is free
        std::byte* chunk = nullptr; // what done() is told
    };

    // The engine's side: room for `bytes`, at most a payload.
    block place(size_t bytes)
    {
        const size_t need = payload_memory::on_lines(bytes);
        // Everything placed has been read: the head of the chunk is the memory touched last.
        if (read_.load(std::memory_order_acquire) == placed_) {
            used_ = 0;
        }
        if (current_ == nullptr || used_ + need > chunk_bytes_) {
            std::byte* next = nullptr;
            if (std::byte* const* back = free_.front()) {
                next = *back;
                free_.pop();
            } else if (!unused_.empty()) {
                next = unused_.back();
                unused_.pop_back();
            } else {
                refused_++;
                return {};
            }
            current_ = next;
            used_ = 0;
        }
        placed_++;
        const size_t at = std::exchange(used_, used_ + need);
        return { .data = current_ + at, .chunk = current_ };
    }

    // A consumer has read the oldest block that was not read, which is in `chunk`.
    void done(std::byte* chunk)
    {
        if (chunk != reading_) {
            if (reading_ != nullptr) {
                [[maybe_unused]] const bool pushed = free_.push(reading_);
            }
            reading_ = chunk;
        }
        read_.store(++read_local_, std::memory_order_release);
    }

    // The engine's side: times no chunk was free (the plan makes enough, so this counts a defect).
    [[nodiscard]] uint64_t refusals() const { return refused_; }

private:
    const size_t chunk_bytes_;
    // The engine's.
    std::pmr::vector<std::byte*> unused_;
    std::byte* current_ = nullptr;
    size_t used_ = 0;
    uint64_t placed_ = 0;
    uint64_t refused_ = 0;
    // The consumers'.
    std::byte* reading_ = nullptr;
    uint64_t read_local_ = 0;
    std::atomic<uint64_t> read_{ 0 };
    spsc_ring<std::byte*> free_; // emptied chunks, back to the engine
};

} // namespace mdp
