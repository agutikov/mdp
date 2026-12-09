#pragma once

// Queues that keep their size: a ring of a power of two places, made once from a memory resource, that never grows. A
// push into a ring that is full says so (false); what bounds each queue is stated where it is made (the peer's, the
// instance's), and the plan (memory_plan.h) makes the ring at least that long.
//
// spsc_ring is between one producer and one consumer, without a lock: where several threads are on one side, they hold a
// lock of that side among themselves and the other side takes none. A consumer that reads items before it drops them
// has a read position of its own, at or after the front: peek() is the item at it and pass() moves past it. Such a
// consumer pops only what it has passed.
//
// ring_queue is the same of one thread: a first in, first out store.

#include <algorithm>
#include <atomic>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <memory_resource>
#include <utility>
#include <vector>

namespace mdp {

// Keeps the fields that one side writes out of the cache lines of the other.
// unused-symbol-ok: used by the alignas() of the queue, which the check does not read
inline constexpr size_t cache_line = 64;

template<class T>
class spsc_ring
{
public:
    // A ring of at least `places` places, made from `from`.
    spsc_ring(std::pmr::memory_resource* from, size_t places) :
        items_(std::bit_ceil(std::max<size_t>(places, 2)), std::pmr::polymorphic_allocator<T>(from)), mask_(items_.size() - 1)
    {
    }
    spsc_ring(const spsc_ring&) = delete;
    spsc_ring& operator=(const spsc_ring&) = delete;
    spsc_ring(spsc_ring&&) = delete;
    spsc_ring& operator=(spsc_ring&&) = delete;
    ~spsc_ring() = default;

    // The producer. False, and nothing is pushed, when the ring is full.
    [[nodiscard]] bool push(T item)
    {
        if (pushed_local_ - popped_seen_ >= items_.size()) {
            popped_seen_ = popped_.load(std::memory_order_acquire); // looked at again only when the ring seemed full
            if (pushed_local_ - popped_seen_ >= items_.size()) {
                return false;
            }
        }
        items_[pushed_local_ & mask_] = std::move(item);
        pushed_.store(++pushed_local_, std::memory_order_release);
        return true;
    }

    // Any thread: the items pushed and not yet popped. For the producer it is never less than what is there, for the
    // consumer never more.
    [[nodiscard]] size_t size() const
    {
        const uint64_t out = popped_.load(std::memory_order_acquire);
        return static_cast<size_t>(pushed_.load(std::memory_order_acquire) - out);
    }
    [[nodiscard]] bool empty() const { return size() == 0; }

    // The consumer: the oldest item, or null. It stays until pop().
    T* front()
    {
        if (popped_local_ == pushed_seen_) {
            pushed_seen_ = pushed_.load(std::memory_order_acquire); // looked at again only when the ring seemed empty
            if (popped_local_ == pushed_seen_) {
                return nullptr;
            }
        }
        return &items_[popped_local_ & mask_];
    }

    // The consumer: drops the item front() returned and what it owns.
    void pop()
    {
        items_[popped_local_ & mask_] = T{};
        popped_.store(++popped_local_, std::memory_order_release);
    }

    // The consumer: the oldest item not passed, or null.
    T* peek()
    {
        const uint64_t at = passed_.load(std::memory_order_relaxed);
        if (at == pushed_seen_) {
            pushed_seen_ = pushed_.load(std::memory_order_acquire);
            if (at == pushed_seen_) {
                return nullptr;
            }
        }
        return &items_[at & mask_];
    }

    // The consumer: moves past the item peek() returned.
    void pass() { passed_.store(passed_.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed); }

    // Any thread: the items pushed and not passed. Read by another than the consumer it may be more than there are.
    [[nodiscard]] size_t unpassed() const
    {
        const uint64_t passed = passed_.load(std::memory_order_relaxed);
        return static_cast<size_t>(pushed_.load(std::memory_order_acquire) - passed);
    }

private:
    std::pmr::vector<T> items_; // a power of two of them
    const size_t mask_;
    // The producer's.
    alignas(cache_line) uint64_t pushed_local_ = 0;
    uint64_t popped_seen_ = 0; // popped_ as the producer last read it: never ahead of it
    std::atomic<uint64_t> pushed_{ 0 };
    // The consumer's.
    alignas(cache_line) uint64_t popped_local_ = 0;
    uint64_t pushed_seen_ = 0; // pushed_ as the consumer last read it: never ahead of it
    std::atomic<uint64_t> popped_{ 0 };
    std::atomic<uint64_t> passed_{ 0 };
};

// First in, first out, of one thread: a ring of a power of two places that does not grow. T is default constructible and
// movable; a popped place is emptied.
template<class T>
class ring_queue
{
public:
    ring_queue(std::pmr::memory_resource* from, size_t places) :
        items_(std::bit_ceil(std::max<size_t>(places, 2)), std::pmr::polymorphic_allocator<T>(from))
    {
    }

    [[nodiscard]] size_t size() const { return size_; }
    [[nodiscard]] bool empty() const { return size_ == 0; }
    [[nodiscard]] T& front() { return items_[head_]; }

    // False, and nothing is pushed, when the ring is full.
    [[nodiscard]] bool push_back(T item)
    {
        if (size_ == items_.size()) {
            return false;
        }
        items_[(head_ + size_) & (items_.size() - 1)] = std::move(item);
        size_++;
        return true;
    }

    void pop_front()
    {
        items_[head_] = T{};
        head_ = (head_ + 1) & (items_.size() - 1);
        size_--;
    }

    void clear()
    {
        while (size_ != 0) {
            pop_front();
        }
    }

private:
    std::pmr::vector<T> items_; // a power of two of them
    size_t head_ = 0;
    size_t size_ = 0;
};

} // namespace mdp
