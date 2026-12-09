#pragma once

// The memory of an instance: one region taken once, every page written (config::memory_limit), and what is made of it.
// Nothing here asks the system for memory after the region: a request that does not fit is refused (std::bad_alloc, or
// a null for the calls that say so), never made good by growing.
//
//   memory_region       the region: mmap with every page populated
//   region_carver       cuts the region into parts at start
//   bump_resource       a part used as a stack of blocks that are given back all at once
//   node_pool           size classes over an upstream: the small blocks of nodes and records, used again by class
//   unit_pool           the equal parts a peer's memory is made of (one for each of the peers the instance may have)
//   large_heap          blocks of any size (the records of larger messages), first fit with the neighbours joined on release
//   block_pool          the equal blocks a message of several datagrams is made of: sent from, or reassembled into

#include "mdp/config.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <memory_resource>
#include <mutex>
#include <new>
#include <string>
#include <utility>
#include <vector>

#ifdef __SANITIZE_ADDRESS__
#define MDP_ADDRESS_SANITIZER 1
#include <sanitizer/asan_interface.h>
#endif

namespace mdp {

inline constexpr size_t memory_alignment = 64; // parts start on a cache line

// A block of a pool that is free cannot be read or written: under AddressSanitizer a view or a send that outlives the block's
// hold on it is a report, not a quiet reading of the next message's bytes. Nothing in other builds.
inline void poison_free_block([[maybe_unused]] const std::byte* block, [[maybe_unused]] size_t bytes)
{
#ifdef MDP_ADDRESS_SANITIZER
    ASAN_POISON_MEMORY_REGION(block, bytes);
#endif
}

inline void unpoison_block([[maybe_unused]] const std::byte* block, [[maybe_unused]] size_t bytes)
{
#ifdef MDP_ADDRESS_SANITIZER
    ASAN_UNPOISON_MEMORY_REGION(block, bytes);
#endif
}

constexpr size_t align_up(size_t n, size_t to)
{
    return (n + to - 1) / to * to;
}

class block_source;

// Where the memory of a window of one peer comes from (sender_window.h, receiver_window.h). The defaults are the heap and
// rings that grow as the ids reach them, which is what a window standing alone (a test) uses; a peer of an instance gives
// its part of the region and has the rings made at their full size.
struct window_memory
{
    std::pmr::memory_resource* nodes = std::pmr::get_default_resource(); // the arrays and the nodes of the sets and maps
    std::pmr::memory_resource* large = std::pmr::get_default_resource(); // what is kept of a larger message: bitmaps, records
    block_source* blocks =
        nullptr;        // where the blocks of a message being reassembled are; null: the window makes its own, from the heap
    bool eager = false; // the rings are made at their full size
};

// Gives an object made by make_pmr back to the resource it came from.
template<class T>
struct pmr_deleter
{
    std::pmr::memory_resource* from = nullptr; // null: the object is not owned (a moved-from pointer)
    void operator()(T* p) const
    {
        if (from != nullptr && p != nullptr) {
            p->~T();
            from->deallocate(p, sizeof(T), alignof(T));
        }
    }
};
template<class T>
using pmr_ptr = std::unique_ptr<T, pmr_deleter<T>>;

// An object made in `from`; throws what `from` throws when it has no room.
template<class T, class... Args>
pmr_ptr<T> make_pmr(std::pmr::memory_resource* from, Args&&... args)
{
    void* const place = from->allocate(sizeof(T), alignof(T));
    try {
        return pmr_ptr<T>(new (place) T(std::forward<Args>(args)...), pmr_deleter<T>{ from });
    } catch (...) {
        from->deallocate(place, sizeof(T), alignof(T));
        throw;
    }
}

// Bytes obtained from the system once. Every page is written when the region is made, so that the kernel hands out none
// later; the time that took is kept.
class memory_region
{
public:
    static constexpr size_t granule = size_t{ 1 } << 21U; // the region is made of whole 2 MiB pages
    // Throws std::system_error when the system refuses.
    explicit memory_region(size_t bytes);
    ~memory_region();
    memory_region(const memory_region&) = delete;
    memory_region& operator=(const memory_region&) = delete;
    memory_region(memory_region&&) = delete;
    memory_region& operator=(memory_region&&) = delete;

    [[nodiscard]] std::byte* data() const { return base_; }
    [[nodiscard]] size_t size() const { return size_; }
    [[nodiscard]] std::chrono::nanoseconds populate_time() const { return populate_; }

private:
    std::byte* base_ = nullptr;
    size_t size_ = 0;
    std::chrono::nanoseconds populate_{ 0 };
};

// Cuts parts off the front of a span, each on a cache line.
class region_carver
{
public:
    region_carver(std::byte* base, size_t size) : next_(base), left_(size) {}

    // Throws std::bad_alloc when the part does not fit: the plan (memory_plan.h) counts every part, so this is a defect.
    std::byte* take(size_t bytes)
    {
        const size_t n = align_up(bytes, memory_alignment);
        if (n > left_) {
            throw std::bad_alloc();
        }
        std::byte* const part = next_;
        next_ += n;
        left_ -= n;
        return part;
    }

    // A table of `n` pointers (the free lists of the block pools and of the slots).
    std::byte** take_pointers(size_t n)
    {
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): the region is bytes, and a part starts on a cache line
        return reinterpret_cast<std::byte**>(take(n * sizeof(std::byte*)));
    }

private:
    std::byte* next_;
    size_t left_;
};

// A span handed out in order. Blocks are not given back one by one: assign() makes the whole span free again.
class bump_resource final : public std::pmr::memory_resource
{
public:
    bump_resource() = default;
    bump_resource(std::byte* base, size_t size) { assign(base, size); }

    void assign(std::byte* base, size_t size)
    {
        base_ = base;
        size_ = size;
        used_ = 0;
    }
    [[nodiscard]] size_t used() const { return used_; }

private:
    void* do_allocate(size_t bytes, size_t align) override
    {
        const size_t at = align_up(used_, std::max<size_t>(align, alignof(std::max_align_t)));
        if (at > size_ || bytes > size_ - at) {
            throw std::bad_alloc();
        }
        used_ = at + bytes;
        return base_ + at;
    }
    void do_deallocate(void* /*p*/, size_t /*bytes*/, size_t /*align*/) override {}
    [[nodiscard]] bool do_is_equal(const std::pmr::memory_resource& other) const noexcept override { return this == &other; }

    std::byte* base_ = nullptr;
    size_t size_ = 0;
    size_t used_ = 0;
};

// Blocks of a power of two bytes (16 to `largest`), made from the upstream when no freed one of the class waits and
// used again when one does. A request above `largest` is the upstream's, whole, and is not given back by this pool.
// Thread safe.
class node_pool final : public std::pmr::memory_resource
{
public:
    explicit node_pool(std::pmr::memory_resource& upstream, size_t largest = default_largest) :
        upstream_(upstream), largest_(largest)
    {
    }

private:
    static constexpr size_t default_largest = 2048;
    static constexpr size_t smallest_class = 4; // 16 bytes
    static constexpr size_t classes = 20;       // up to 8 MiB
    struct freed
    {
        freed* next;
    };

    void* do_allocate(size_t bytes, size_t align) override
    {
        if (bytes > largest_) {
            return upstream_.allocate(bytes, std::max<size_t>(align, alignof(std::max_align_t)));
        }
        const size_t c = class_of(bytes);
        {
            const std::scoped_lock lock(m_);
            if (freed* const f = free_[c]) {
                free_[c] = f->next;
                return f;
            }
        }
        return upstream_.allocate(size_t{ 1 } << c, std::max<size_t>(align, alignof(std::max_align_t)));
    }
    void do_deallocate(void* p, size_t bytes, size_t /*align*/) override
    {
        if (bytes > largest_) {
            return;
        }
        const size_t c = class_of(bytes);
        const std::scoped_lock lock(m_);
        auto* const f = static_cast<freed*>(p);
        f->next = free_[c];
        free_[c] = f;
    }
    [[nodiscard]] bool do_is_equal(const std::pmr::memory_resource& other) const noexcept override { return this == &other; }

    static size_t class_of(size_t bytes)
    {
        return std::max<size_t>(smallest_class, static_cast<size_t>(std::bit_width(std::max<size_t>(bytes, 1) - 1)));
    }

    std::pmr::memory_resource& upstream_;
    const size_t largest_;
    std::mutex m_;
    std::array<freed*, classes> free_{};
};

// `count` equal parts of `unit_bytes`; take() hands one out, give() takes it back.
class unit_pool
{
public:
    unit_pool(std::byte* base, size_t unit_bytes, size_t count) : base_(base), unit_bytes_(unit_bytes), count_(count)
    {
        free_.reserve(count);
        for (size_t i = count; i > 0; i--) {
            free_.push_back(base + ((i - 1) * unit_bytes));
        }
    }

    // Null when every part is out.
    std::byte* take()
    {
        const std::scoped_lock lock(m_);
        if (free_.empty()) {
            return nullptr;
        }
        std::byte* const unit = free_.back();
        free_.pop_back();
        high_ = std::max(high_, count_ - free_.size());
        return unit;
    }
    void give(std::byte* unit)
    {
        const std::scoped_lock lock(m_);
        free_.push_back(unit);
    }

    [[nodiscard]] size_t unit_bytes() const { return unit_bytes_; }
    [[nodiscard]] size_t count() const { return count_; }
    // Which of the parts `unit` is: 0 to count() - 1.
    [[nodiscard]] size_t index_of(const std::byte* unit) const { return static_cast<size_t>(unit - base_) / unit_bytes_; }
    [[nodiscard]] size_t in_use() const
    {
        const std::scoped_lock lock(m_);
        return count_ - free_.size();
    }
    [[nodiscard]] size_t high_water() const
    {
        const std::scoped_lock lock(m_);
        return high_;
    }

private:
    std::byte* const base_;
    const size_t unit_bytes_;
    const size_t count_;
    mutable std::mutex m_;
    std::vector<std::byte*> free_; // as many places as parts: never grows
    size_t high_ = 0;
};

// One peer's part of the region: a part of `units` and the resources made of it, which the peer's arrays and nodes come
// from. The part goes back when the peer's record is gone. Declared first in the record, so that it is the last of its
// members to go.
class peer_memory
{
public:
    // Throws peer_limit_error when every part is out.
    peer_memory(unit_pool& units, size_t max_peers) : units_(units), unit_(units.take()), nodes_(bump_)
    {
        if (unit_ == nullptr) {
            throw peer_limit_error("mdp: no memory is free for another peer (max_peers " + std::to_string(max_peers) + ")",
                                   max_peers);
        }
        bump_.assign(unit_, units.unit_bytes());
    }
    ~peer_memory() { units_.give(unit_); }
    peer_memory(const peer_memory&) = delete;
    peer_memory& operator=(const peer_memory&) = delete;
    peer_memory(peer_memory&&) = delete;
    peer_memory& operator=(peer_memory&&) = delete;

    // The arrays (whole, from the front of the part) and the nodes (by class) of the peer.
    [[nodiscard]] std::pmr::memory_resource* resource() { return &nodes_; }
    // Which of the instance's parts this is (0 to max_peers - 1): what the pools of blocks account a peer by.
    [[nodiscard]] size_t index() const { return units_.index_of(unit_); }

private:
    unit_pool& units_;
    std::byte* unit_;
    bump_resource bump_;
    node_pool nodes_;
};

// Where the blocks of a message of several datagrams come from and go back to. A message takes all its blocks or none.
// `who` is the part of the region of the peer that asks (memory_region: peer_memory::index()); a source with no
// guarantees ignores it.
class block_source
{
public:
    block_source() = default;
    block_source(const block_source&) = delete;
    block_source& operator=(const block_source&) = delete;
    block_source(block_source&&) = delete;
    block_source& operator=(block_source&&) = delete;
    virtual ~block_source() = default;

    // Bytes of a block's payload (config::block_size).
    [[nodiscard]] virtual size_t block_bytes() const = 0;
    // `n` blocks into `out`; false, and none, when they are not there for `who`.
    virtual bool take(std::byte** out, size_t n, size_t who) = 0;
    // `n` blocks back, that `who` took.
    virtual void give(std::byte* const* blocks, size_t n, size_t who) = 0;
};

// The blocks of one span of the region, equal and aligned (`stride` apart), and the list of those that are free, last
// freed first taken. Each of `peers` parts is guaranteed `guaranteed` blocks whatever the others hold; the rest are shared,
// first come, first served (the slots of payload_memory.h are drawn the same way). Reassembly has no guarantees: peers 0.
// One lock, taken once a message, not a block. Thread safe.
class block_pool final : public block_source
{
public:
    // `list` has room for `count` pointers and `peers` counts of the blocks each part holds are made (here, once).
    block_pool(std::byte* base,
               std::byte** list,
               size_t stride,
               size_t block_bytes,
               size_t count,
               size_t peers,
               size_t guaranteed) :
        block_bytes_(block_bytes), count_(count), list_(list), left_(count), guaranteed_(peers == 0 ? 0 : guaranteed),
        shared_(count - std::min(count, peers * guaranteed_)), held_(peers, 0)
    {
        for (size_t i = 0; i < count; i++) {
            list_[i] = base + ((count - 1 - i) * stride);
            poison_free_block(list_[i], block_bytes);
        }
    }

    block_pool(const block_pool&) = delete;
    block_pool& operator=(const block_pool&) = delete;
    block_pool(block_pool&&) = delete;
    block_pool& operator=(block_pool&&) = delete;
    // The region goes back to the system: what is free in it is not poisoned any more.
    ~block_pool() override
    {
        for (size_t i = 0; i < left_; i++) {
            unpoison_block(list_[i], block_bytes_);
        }
    }

    [[nodiscard]] size_t block_bytes() const override { return block_bytes_; }

    bool take(std::byte** out, size_t n, size_t who) override
    {
        const std::scoped_lock lock(m_);
        // With no parts (peers == 0) the blocks are one pool: nothing is guaranteed, nothing counted apart.
        const size_t have = held_.empty() ? 0 : held_[who];
        const size_t own = have < guaranteed_ ? std::min(n, guaranteed_ - have) : 0;
        const size_t shared = held_.empty() ? 0 : n - own;
        if (n > left_ || shared > shared_ - shared_used_) {
            refused_++;
            return false;
        }
        for (size_t i = 0; i < n; i++) {
            out[i] = list_[--left_];
            unpoison_block(out[i], block_bytes_);
        }
        if (!held_.empty()) {
            held_[who] += static_cast<uint32_t>(n);
        }
        shared_used_ += shared;
        used_ += n;
        high_ = std::max(high_, used_);
        return true;
    }

    void give(std::byte* const* blocks, size_t n, size_t who) override
    {
        const std::scoped_lock lock(m_);
        for (size_t i = 0; i < n; i++) {
            list_[left_++] = blocks[i];
            poison_free_block(blocks[i], block_bytes_);
        }
        if (!held_.empty()) {
            const size_t have = held_[who];
            const size_t above_before = have > guaranteed_ ? have - guaranteed_ : 0;
            const size_t above_after = have - n > guaranteed_ ? have - n - guaranteed_ : 0;
            shared_used_ -= above_before - above_after;
            held_[who] -= static_cast<uint32_t>(n);
        }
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
    // Requests that could not be served.
    [[nodiscard]] uint64_t refusals() const
    {
        const std::scoped_lock lock(m_);
        return refused_;
    }

private:
    const size_t block_bytes_;
    const size_t count_;
    std::byte** const list_;
    mutable std::mutex m_;
    size_t left_;
    const size_t guaranteed_;
    const size_t shared_;
    std::vector<uint32_t> held_; // per part
    size_t shared_used_ = 0;
    size_t used_ = 0;
    size_t high_ = 0;
    uint64_t refused_ = 0;
};

// Blocks made one by one from the heap: for a window that stands alone (a test), which has no region.
class heap_blocks final : public block_source
{
public:
    explicit heap_blocks(size_t block_bytes) : block_bytes_(block_bytes) {}

    [[nodiscard]] size_t block_bytes() const override { return block_bytes_; }
    bool take(std::byte** out, size_t n, size_t /*who*/) override
    {
        for (size_t i = 0; i < n; i++) {
            out[i] = new std::byte[block_bytes_]; // NOLINT(cppcoreguidelines-owning-memory): given back by give()
        }
        used_ += n;
        return true;
    }
    void give(std::byte* const* blocks, size_t n, size_t /*who*/) override
    {
        for (size_t i = 0; i < n; i++) {
            delete[] blocks[i]; // NOLINT(cppcoreguidelines-owning-memory): made by take()
        }
        used_ -= n;
    }

private:
    const size_t block_bytes_;
    size_t used_ = 0;
};

// Blocks of any size from one span: the first free block that fits, split when it is larger; a block that is given back
// joins its free neighbours. Fragmentation can make a request fail while the free bytes would hold it: callers that
// must not fail make their requests where a failure can be answered (a refused message), never in the engine.
// Thread safe.
class large_heap final : public std::pmr::memory_resource
{
public:
    large_heap(std::byte* base, size_t size);

    [[nodiscard]] size_t size() const { return size_; }
    [[nodiscard]] size_t in_use() const { return in_use_.load(std::memory_order_relaxed); }
    [[nodiscard]] size_t high_water() const { return high_.load(std::memory_order_relaxed); }
    [[nodiscard]] uint64_t refusals() const { return refusals_.load(std::memory_order_relaxed); }

private:
    struct block;
    static constexpr size_t block_alignment = 16; // the alignment of every block, and the size of the header
    static constexpr size_t header_bytes = block_alignment;
    static constexpr size_t smallest_block = 32; // the header and the two links of a free block
    static constexpr size_t classes = 48;

    void* do_allocate(size_t bytes, size_t align) override;
    void do_deallocate(void* p, size_t bytes, size_t align) override;
    [[nodiscard]] bool do_is_equal(const std::pmr::memory_resource& other) const noexcept override { return this == &other; }

    void link(block* b);
    void unlink(block* b);
    static size_t class_of(size_t bytes) { return static_cast<size_t>(std::bit_width(bytes)) - 1; }

    std::byte* base_;
    const size_t size_;
    mutable std::mutex m_;
    std::array<block*, classes> free_{};
    std::atomic<size_t> in_use_{ 0 };
    std::atomic<size_t> high_{ 0 };
    std::atomic<uint64_t> refusals_{ 0 };
};

} // namespace mdp
