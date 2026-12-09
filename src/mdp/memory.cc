#include "memory.h"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstddef>
#include <cstring>
#include <mutex>
#include <sys/mman.h>
#include <system_error>

namespace mdp {

memory_region::memory_region(size_t bytes) : size_(align_up(bytes, granule))
{
    const auto start = std::chrono::steady_clock::now();
    // MAP_POPULATE writes every page before the call returns, with the huge pages the system gives without being asked
    // (madvise(MADV_HUGEPAGE) and MADV_POPULATE_WRITE were both slower: the system compacts memory for each page).
    void* const p = ::mmap(nullptr, size_, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_POPULATE, -1, 0);
    if (p == MAP_FAILED) {
        throw std::system_error(errno, std::generic_category(), "mmap of the memory region (config::memory_limit)");
    }
    base_ = static_cast<std::byte*>(p);
    populate_ = std::chrono::steady_clock::now() - start;
}

memory_region::~memory_region()
{
    if (base_ != nullptr) {
        ::munmap(base_, size_);
    }
}

// NOLINTBEGIN(cppcoreguidelines-pro-type-reinterpret-cast): the heap turns the bytes of its span into block headers and links,
// and back
// ---- large_heap ----------------------------------------------------------------------------------------------

struct large_heap::block
{
    size_t size_used; // the bytes of the block, header included (a multiple of 16); the lowest bit: in use
    size_t before;    // the bytes of the block in front of this one, 0 for the first
    // A free block only, in the place of the payload:
    block* next;
    block* prev;

    [[nodiscard]] size_t bytes() const { return size_used & ~size_t{ 1 }; }
    [[nodiscard]] bool used() const { return (size_used & 1U) != 0; }
};

large_heap::large_heap(std::byte* base, size_t size) : base_(base), size_(size / block_alignment * block_alignment)
{
    if (size_ < smallest_block) {
        return;
    }
    auto* const first = reinterpret_cast<block*>(base_);
    first->size_used = size_;
    first->before = 0;
    link(first);
}

void large_heap::link(block* b)
{
    const size_t c = class_of(b->bytes());
    b->prev = nullptr;
    b->next = free_[c];
    if (b->next != nullptr) {
        b->next->prev = b;
    }
    free_[c] = b;
}

void large_heap::unlink(block* b)
{
    if (b->prev != nullptr) {
        b->prev->next = b->next;
    } else {
        free_[class_of(b->bytes())] = b->next;
    }
    if (b->next != nullptr) {
        b->next->prev = b->prev;
    }
}

void* large_heap::do_allocate(size_t bytes, size_t align)
{
    if (align > block_alignment || bytes > size_) {
        refusals_.fetch_add(1, std::memory_order_relaxed);
        throw std::bad_alloc();
    }
    const size_t need = std::max(align_up(bytes, block_alignment) + header_bytes, smallest_block);
    const std::scoped_lock lock(m_);
    block* found = nullptr;
    for (block* b = free_[class_of(need)]; b != nullptr; b = b->next) {
        if (b->bytes() >= need) {
            found = b;
            break;
        }
    }
    for (size_t c = class_of(need) + 1; found == nullptr && c < classes; c++) {
        found = free_[c];
    }
    if (found == nullptr) {
        refusals_.fetch_add(1, std::memory_order_relaxed);
        throw std::bad_alloc();
    }
    unlink(found);
    size_t take = found->bytes();
    if (take - need >= smallest_block) {
        auto* const rest = reinterpret_cast<block*>(reinterpret_cast<std::byte*>(found) + need);
        rest->size_used = take - need;
        rest->before = need;
        auto* const after = reinterpret_cast<std::byte*>(rest) + rest->bytes();
        if (after < base_ + size_) {
            reinterpret_cast<block*>(after)->before = rest->bytes();
        }
        link(rest);
        take = need;
    }
    found->size_used = take | 1U;
    const size_t now = in_use_.fetch_add(take, std::memory_order_relaxed) + take;
    if (now > high_.load(std::memory_order_relaxed)) {
        high_.store(now, std::memory_order_relaxed);
    }
    return reinterpret_cast<std::byte*>(found) + header_bytes;
}

void large_heap::do_deallocate(void* p, size_t /*bytes*/, size_t /*align*/)
{
    auto* b = reinterpret_cast<block*>(static_cast<std::byte*>(p) - header_bytes);
    const std::scoped_lock lock(m_);
    in_use_.fetch_sub(b->bytes(), std::memory_order_relaxed);
    size_t total = b->bytes();
    auto* const after = reinterpret_cast<std::byte*>(b) + total;
    if (after < base_ + size_) {
        auto* const next = reinterpret_cast<block*>(after);
        if (!next->used()) {
            unlink(next);
            total += next->bytes();
        }
    }
    if (b->before != 0) {
        auto* const previous = reinterpret_cast<block*>(reinterpret_cast<std::byte*>(b) - b->before);
        if (!previous->used()) {
            unlink(previous);
            total += previous->bytes();
            b = previous;
        }
    }
    b->size_used = total;
    auto* const end = reinterpret_cast<std::byte*>(b) + total;
    if (end < base_ + size_) {
        reinterpret_cast<block*>(end)->before = total;
    }
    link(b);
}

// NOLINTEND(cppcoreguidelines-pro-type-reinterpret-cast)

} // namespace mdp
