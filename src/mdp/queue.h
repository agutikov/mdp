#pragma once

// A queue between one producer and one consumer, without a lock: where several threads are on one side, they hold a
// lock of that side among themselves and the other side takes none.
//
// The items are kept in chunks. A chunk is allocated when the producer needs one and has none to use again, and the
// consumer hands the chunk it has emptied back, so that the memory follows what is in the queue and a queue that stays
// short allocates nothing more. The queue itself has no bound: the producer asks size().

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <utility>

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
        chunk* c = head_ != nullptr ? head_ : first_.load(std::memory_order_acquire);
        while (c != nullptr) {
            const std::unique_ptr<chunk> owned(c);
            c = owned->next.load(std::memory_order_acquire);
        }
        const std::unique_ptr<chunk> unused(spare_.load(std::memory_order_acquire));
    }

    // The producer.
    void push(T item)
    {
        if (tail_ == nullptr || tail_pos_ == Items) {
            chunk* c = spare_.exchange(nullptr, std::memory_order_acq_rel);
            if (c == nullptr) {
                c = std::make_unique<chunk>().release();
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
            emptied->next.store(nullptr, std::memory_order_relaxed);
            const std::unique_ptr<chunk> unused(spare_.exchange(emptied, std::memory_order_acq_rel));
        }
        return &head_->items[head_pos_];
    }

    // The consumer: drops the item front() returned and what it owns.
    void pop()
    {
        head_->items[head_pos_++] = T{};
        popped_.store(++popped_local_, std::memory_order_release);
    }

private:
    struct chunk
    {
        std::array<T, Items> items{};
        std::atomic<chunk*> next{ nullptr };
    };

    // The producer's.
    alignas(cache_line) chunk* tail_ = nullptr;
    size_t tail_pos_ = 0;
    uint64_t pushed_local_ = 0;
    std::atomic<uint64_t> pushed_{ 0 };
    std::atomic<chunk*> first_{ nullptr };
    // The consumer's.
    alignas(cache_line) chunk* head_ = nullptr;
    size_t head_pos_ = 0;
    uint64_t popped_local_ = 0;
    std::atomic<uint64_t> popped_{ 0 };
    // An emptied chunk on its way back to the producer.
    std::atomic<chunk*> spare_{ nullptr };
};

} // namespace mdp
