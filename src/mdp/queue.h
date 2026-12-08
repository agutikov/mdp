#pragma once

// A queue between one producer and one consumer, without a lock: where several threads are on one side, they hold a
// lock of that side among themselves and the other side takes none.
//
// A consumer that reads items before it drops them has a read position of its own, at or after the front: peek() is the
// item at it and pass() moves past it. Such a consumer pops only what it has passed.
//
// The items are kept in chunks. A chunk is allocated when the producer needs one and has none to use again, and the
// consumer hands every chunk it has emptied back: a queue allocates only while it is longer than it has ever been, and
// its memory stays at that length until it goes. The queue itself has no bound: the producer asks size().
//
// ring_queue is the same of one thread: a first in, first out store that keeps its size.

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

namespace mdp {

// Keeps the fields that one side writes out of the cache lines of the other.
// unused-symbol-ok: used by the alignas() of the queue, which the check does not read
inline constexpr size_t cache_line = 64;

template<class T, size_t Items>
class spsc_queue
{
public:
    spsc_queue() = default;
    spsc_queue(const spsc_queue&) = delete;
    spsc_queue& operator=(const spsc_queue&) = delete;
    spsc_queue(spsc_queue&&) = delete;
    spsc_queue& operator=(spsc_queue&&) = delete;

    ~spsc_queue()
    {
        drop(head_ != nullptr ? head_ : first_.load(std::memory_order_acquire));
        drop(spare_.load(std::memory_order_acquire));
        drop(reuse_);
    }

    // The producer.
    void push(T item)
    {
        if (tail_ == nullptr || tail_pos_ == Items) {
            if (reuse_ == nullptr) {
                reuse_ = spare_.exchange(nullptr, std::memory_order_acquire);
            }
            chunk* c = reuse_;
            if (c == nullptr) {
                c = std::make_unique<chunk>().release();
            } else {
                reuse_ = c->next.load(std::memory_order_relaxed);
                c->next.store(nullptr, std::memory_order_relaxed);
            }
            if (tail_ == nullptr) {
                first_.store(c, std::memory_order_release);
            } else {
                tail_->next.store(c, std::memory_order_release);
            }
            tail_ = c;
            tail_pos_ = 0;
        }
        tail_->items[tail_pos_++] = std::move(item);
        pushed_.store(++pushed_local_, std::memory_order_release);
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
        if (popped_local_ == pushed_.load(std::memory_order_acquire)) {
            return nullptr;
        }
        if (head_ == nullptr) {
            head_ = first_.load(std::memory_order_acquire);
        }
        if (head_pos_ == Items) {
            chunk* emptied = head_;
            head_ = emptied->next.load(std::memory_order_acquire);
            head_pos_ = 0;
            if (look_ == emptied) { // the read position stood at the end of it
                look_ = head_;
                look_pos_ = 0;
            }
            // Only the producer takes from the list, and it takes all of it: the push needs no more than this.
            chunk* top = spare_.load(std::memory_order_relaxed);
            emptied->next.store(top, std::memory_order_relaxed);
            while (!spare_.compare_exchange_weak(top, emptied, std::memory_order_release, std::memory_order_relaxed)) {
                emptied->next.store(top, std::memory_order_relaxed);
            }
        }
        return &head_->items[head_pos_];
    }

    // The consumer: drops the item front() returned and what it owns.
    void pop()
    {
        head_->items[head_pos_++] = T{};
        popped_.store(++popped_local_, std::memory_order_release);
    }

    // The consumer: the oldest item not passed, or null.
    T* peek()
    {
        if (passed_.load(std::memory_order_relaxed) == pushed_.load(std::memory_order_acquire)) {
            return nullptr;
        }
        if (look_ == nullptr) {
            look_ = first_.load(std::memory_order_acquire);
        }
        if (look_pos_ == Items) {
            look_ = look_->next.load(std::memory_order_acquire);
            look_pos_ = 0;
        }
        return &look_->items[look_pos_];
    }

    // The consumer: moves past the item peek() returned.
    void pass()
    {
        look_pos_++;
        passed_.store(passed_.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
    }

    // Any thread: the items pushed and not passed. Read by another than the consumer it may be more than there are.
    [[nodiscard]] size_t unpassed() const
    {
        const uint64_t passed = passed_.load(std::memory_order_relaxed);
        return static_cast<size_t>(pushed_.load(std::memory_order_acquire) - passed);
    }

private:
    struct chunk
    {
        std::array<T, Items> items{};
        std::atomic<chunk*> next{ nullptr };
    };

    // A chunk and those linked after it.
    static void drop(chunk* c)
    {
        while (c != nullptr) {
            const std::unique_ptr<chunk> owned(c);
            c = owned->next.load(std::memory_order_acquire);
        }
    }

    // The producer's.
    alignas(cache_line) chunk* tail_ = nullptr;
    chunk* reuse_ = nullptr; // emptied chunks taken back
    size_t tail_pos_ = 0;
    uint64_t pushed_local_ = 0;
    std::atomic<uint64_t> pushed_{ 0 };
    std::atomic<chunk*> first_{ nullptr };
    // The consumer's.
    alignas(cache_line) chunk* head_ = nullptr;
    size_t head_pos_ = 0;
    uint64_t popped_local_ = 0;
    std::atomic<uint64_t> popped_{ 0 };
    chunk* look_ = nullptr; // the read position
    size_t look_pos_ = 0;
    std::atomic<uint64_t> passed_{ 0 };
    // The emptied chunks on their way back to the producer, linked by `next`.
    std::atomic<chunk*> spare_{ nullptr };
};

// First in, first out, of one thread: a ring that doubles when it is full and does not shrink, so that it allocates
// only while it holds more than it ever has. T is default constructible and movable; a popped place is emptied.
template<class T>
class ring_queue
{
public:
    using value_type = T; // unused-symbol-ok: std::back_inserter reads it

    [[nodiscard]] size_t size() const { return size_; }
    [[nodiscard]] bool empty() const { return size_ == 0; }
    [[nodiscard]] T& front() { return items_[head_]; }

    void push_back(T item)
    {
        if (size_ == items_.size()) {
            grow();
        }
        items_[(head_ + size_) & (items_.size() - 1)] = std::move(item);
        size_++;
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
    static constexpr size_t first_size = 16;

    void grow()
    {
        std::vector<T> bigger(items_.empty() ? first_size : 2 * items_.size());
        for (size_t i = 0; i < size_; i++) {
            bigger[i] = std::move(items_[(head_ + i) & (items_.size() - 1)]);
        }
        items_ = std::move(bigger);
        head_ = 0;
    }

    std::vector<T> items_; // a power of two of them, or none
    size_t head_ = 0;
    size_t size_ = 0;
};

} // namespace mdp
