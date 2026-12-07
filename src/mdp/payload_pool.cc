#include "payload_pool.h"

#include "mdp/buffer.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cstddef>
#include <mutex>
#include <span>
#include <vector>

namespace mdp {
namespace {

constexpr size_t smallest_shift = std::countr_zero(pool_smallest_block);
constexpr size_t sizes = std::countr_zero(pool_largest_block) - smallest_shift + 1;

// In front of the bytes of a block: which list it belongs to. The size of the strictest alignment, so that the bytes keep
// the alignment of the allocation.
constexpr size_t prefix = alignof(std::max_align_t);

// A thread moves blocks between its own list and the shared one in batches of this many bytes, of at least one block and at
// most most_batch of them, and keeps up to two batches.
constexpr size_t batch_bytes = size_t{ 256 } << 10U;
constexpr size_t most_batch = 64;

size_t size_index(size_t size)
{
    return static_cast<size_t>(std::countr_zero(std::bit_ceil(std::max(size, pool_smallest_block)))) - smallest_shift;
}
constexpr size_t block_bytes(size_t index)
{
    return pool_smallest_block << index;
}
constexpr size_t batch_of(size_t index)
{
    return std::clamp<size_t>(batch_bytes / block_bytes(index), 1, most_batch);
}

struct shared_list
{
    std::mutex mutex;
    std::vector<std::byte*> free; // guarded by mutex; the blocks, prefix included
};

std::atomic<size_t> bytes_kept_per_size{ 0 }; // the bound of each shared list (pool_keep)

// Never destroyed: threads release buffers while the process ends.
std::array<shared_list, sizes>& shared()
{
    // NOLINTNEXTLINE(cppcoreguidelines-owning-memory): kept for as long as the process
    static auto* const lists = new std::array<shared_list, sizes>();
    return *lists;
}

// Moves the last `count` blocks of a thread's list to the shared one; what that does not take is freed.
void give_back(size_t index, std::vector<std::byte*>& own, size_t count)
{
    const size_t bound = bytes_kept_per_size.load(std::memory_order_relaxed);
    {
        shared_list& list = shared()[index];
        const std::scoped_lock lock(list.mutex);
        while (count > 0 && !own.empty() && (list.free.size() + 1) * block_bytes(index) <= bound) {
            list.free.push_back(own.back());
            own.pop_back();
            count--;
        }
    }
    while (count > 0 && !own.empty()) {
        delete[] own.back(); // NOLINT(cppcoreguidelines-owning-memory): the block was made with new[]
        own.pop_back();
        count--;
    }
}

thread_local bool thread_lists_gone = false; // trivially destructible: readable while the thread ends

struct thread_lists
{
    std::array<std::vector<std::byte*>, sizes> free;

    thread_lists() = default;
    thread_lists(const thread_lists&) = delete;
    thread_lists& operator=(const thread_lists&) = delete;
    thread_lists(thread_lists&&) = delete;
    thread_lists& operator=(thread_lists&&) = delete;
    ~thread_lists()
    {
        for (size_t i = 0; i < sizes; i++) {
            give_back(i, free[i], free[i].size());
        }
        thread_lists_gone = true;
    }
};

thread_lists* own_lists()
{
    if (thread_lists_gone) {
        return nullptr;
    }
    thread_local thread_lists lists;
    return &lists;
}

std::byte* take_block(size_t index)
{
    if (thread_lists* mine = own_lists()) {
        std::vector<std::byte*>& own = mine->free[index];
        if (own.empty()) {
            shared_list& list = shared()[index];
            const std::scoped_lock lock(list.mutex);
            const size_t n = std::min(batch_of(index), list.free.size());
            own.insert(own.end(), list.free.end() - static_cast<std::ptrdiff_t>(n), list.free.end());
            list.free.resize(list.free.size() - n);
        }
        if (!own.empty()) {
            std::byte* block = own.back();
            own.pop_back();
            return block;
        }
    }
    // NOLINTNEXTLINE(cppcoreguidelines-owning-memory): owned by a buffer, then by a list
    auto* block = new std::byte[prefix + block_bytes(index)];
    *block = static_cast<std::byte>(index);
    return block;
}

// The release function of a pooled buffer.
// cppcheck-suppress constParameterCallback
void release_block(std::byte* bytes) noexcept
{
    std::byte* block = bytes - prefix; // NOLINT(cppcoreguidelines-pro-bounds-pointer-arithmetic): its prefix
    const auto index = static_cast<size_t>(*block);
    if (thread_lists* mine = own_lists()) {
        std::vector<std::byte*>& own = mine->free[index];
        own.push_back(block);
        if (own.size() >= 2 * batch_of(index)) {
            give_back(index, own, batch_of(index));
        }
        return;
    }
    delete[] block; // NOLINT(cppcoreguidelines-owning-memory): the block was made with new[]
}

} // namespace

void pool_keep(size_t bytes_per_size)
{
    size_t before = bytes_kept_per_size.load(std::memory_order_relaxed);
    while (before < bytes_per_size &&
           !bytes_kept_per_size.compare_exchange_weak(before, bytes_per_size, std::memory_order_relaxed)) {
    }
}

buffer pooled_copy(std::span<const std::byte> bytes)
{
    if (bytes.empty() || bytes.size() > pool_largest_block) {
        return buffer(bytes);
    }
    const size_t index = size_index(bytes.size());
    // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-pointer-arithmetic): the bytes behind the prefix
    std::byte* storage = take_block(index) + prefix;
    std::ranges::copy(bytes, storage);
    return buffer::adopt(storage, bytes.size(), block_bytes(index), &release_block);
}

size_t pool_free_bytes(size_t size)
{
    if (size > pool_largest_block) {
        return 0;
    }
    const size_t index = size_index(size);
    shared_list& list = shared()[index];
    const std::scoped_lock lock(list.mutex);
    return list.free.size() * block_bytes(index);
}

} // namespace mdp
