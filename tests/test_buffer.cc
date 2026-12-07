// mdp::buffer: ownership, copy from a span, resize within capacity, storage given with its release function; and the free
// lists of payload storage (src/mdp/payload_pool.h).
#include "check.h"

#include "mdp/buffer.h"
#include "payload_pool.h"

#include <algorithm>
#include <array>
#include <memory>
#include <random>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

static_assert(!std::is_copy_constructible_v<mdp::buffer>);
static_assert(!std::is_copy_assignable_v<mdp::buffer>);
static_assert(std::is_nothrow_move_constructible_v<mdp::buffer>);

namespace {

int released = 0;
void note_release(std::byte* storage) noexcept
{
    released++;
    delete[] storage;
}

// Storage that a buffer was given goes back through its function, once, wherever the buffer was moved to.
void adopted()
{
    {
        auto a = mdp::buffer::adopt(new std::byte[16], 10, 16, &note_release);
        CHECK_EQ(a.size(), 10u);
        CHECK_EQ(a.capacity(), 16u);
        mdp::buffer b(std::move(a));
        mdp::buffer c;
        c = std::move(b);
        CHECK(c.resize(16));
        CHECK_EQ(released, 0);
    }
    CHECK_EQ(released, 1);
}

std::vector<std::byte> bytes_of(size_t size, uint32_t seed)
{
    std::mt19937 rng(seed);
    std::vector<std::byte> v(size);
    for (std::byte& x : v) {
        x = static_cast<std::byte>(rng() & 0xFFU);
    }
    return v;
}

// A pooled copy holds the bytes in storage of the next power of two, which the next copy of that size gets again; beyond
// the largest block it is a plain copy.
void pooled()
{
    const auto small = bytes_of(5000, 1);
    const std::byte* first = nullptr;
    {
        const mdp::buffer b = mdp::pooled_copy(small);
        CHECK_EQ(b.size(), 5000u);
        CHECK_EQ(b.capacity(), 8192u);
        CHECK(std::ranges::equal(b.cspan(), small));
        first = b.data();
    }
    {
        const auto other = bytes_of(8192, 2);
        const mdp::buffer b = mdp::pooled_copy(other);
        CHECK(b.data() == first);
        CHECK(std::ranges::equal(b.cspan(), other));
    }
    CHECK_EQ(mdp::pooled_copy(bytes_of(1, 3)).capacity(), mdp::pool_smallest_block);
    CHECK_EQ(mdp::pooled_copy(bytes_of(mdp::pool_largest_block, 4)).capacity(), mdp::pool_largest_block);
    CHECK_EQ(mdp::pooled_copy(bytes_of(mdp::pool_largest_block + 1, 5)).capacity(), mdp::pool_largest_block + 1);
    CHECK(mdp::pooled_copy({}).empty());
}

// Taken by one thread and released by another, many times: the bytes stay each buffer's own, and the blocks come back
// through the shared list, which stays within its bound.
void across_threads()
{
    constexpr size_t bound = size_t{ 1 } << 20U;
    constexpr int rounds = 200;
    constexpr int in_round = 300;
    for (int r = 0; r < rounds; r++) {
        std::vector<std::pair<mdp::buffer, uint32_t>> made;
        made.reserve(in_round);
        for (int i = 0; i < in_round; i++) {
            const auto seed = static_cast<uint32_t>((r * in_round) + i);
            made.emplace_back(mdp::pooled_copy(bytes_of(100 + (seed % 4000), seed)), seed);
        }
        std::thread other([&made] {
            for (const auto& [b, seed] : made) {
                CHECK(std::ranges::equal(b.cspan(), bytes_of(100 + (seed % 4000), seed)));
            }
            made.clear();
        });
        other.join();
        if (check::failures() != 0) {
            return;
        }
    }
    const size_t kept = mdp::pool_free_bytes(4096);
    CHECK(kept > 0);
    CHECK(kept <= bound);
}

} // namespace

int main()
{
    // 300 buffers of up to 4 KiB a round: more than a bound of 1 MiB per size keeps.
    mdp::pool_keep(size_t{ 1 } << 20U);
    mdp::pool_keep(1); // a smaller one does not lower it
    adopted();
    pooled();
    across_threads();
    mdp::buffer empty;
    CHECK_EQ(empty.size(), 0u);
    CHECK_EQ(empty.capacity(), 0u);
    CHECK(empty.empty());
    CHECK(empty.cspan().empty());

    std::array<std::byte, 4> src = { std::byte{ 1 }, std::byte{ 2 }, std::byte{ 3 }, std::byte{ 4 } };
    mdp::buffer b{ std::span<const std::byte>(src) };
    CHECK_EQ(b.size(), 4u);
    CHECK_EQ(b.capacity(), 4u);
    CHECK(b.data() != src.data()); // a copy
    CHECK(b.cspan()[2] == std::byte{ 3 });
    b.span()[2] = std::byte{ 9 };
    CHECK(src[2] == std::byte{ 3 });

    CHECK(b.resize(2));
    CHECK_EQ(b.size(), 2u);
    CHECK_EQ(b.capacity(), 4u);
    CHECK(!b.resize(5));
    CHECK_EQ(b.size(), 2u);

    mdp::buffer moved(std::move(b));
    CHECK_EQ(moved.size(), 2u);
    CHECK_EQ(b.size(), 0u); // NOLINT: moved-from state is defined
    CHECK(b.data() == nullptr);
    mdp::buffer assigned;
    assigned = std::move(moved);
    CHECK_EQ(assigned.size(), 2u);
    CHECK(assigned.cspan()[0] == std::byte{ 1 });

    mdp::buffer zero{ std::span<const std::byte>() };
    CHECK(zero.empty());

    // Sized buffer: capacity equals size, bytes are writable through the span view.
    mdp::buffer sized(size_t{ 8 });
    CHECK_EQ(sized.size(), 8u);
    CHECK_EQ(sized.capacity(), 8u);
    CHECK_EQ(sized.span().size(), 8u);
    for (size_t i = 0; i < sized.size(); i++) {
        sized.span()[i] = std::byte(i);
    }
    CHECK(sized.cspan().data() == sized.data());
    CHECK(sized.cspan()[7] == std::byte{ 7 });

    // Shrink and grow back within capacity keeps the bytes; beyond capacity fails.
    CHECK(sized.resize(0));
    CHECK(sized.empty());
    CHECK_EQ(sized.capacity(), 8u);
    CHECK(sized.resize(8));
    CHECK(sized.cspan()[7] == std::byte{ 7 });
    CHECK(!sized.resize(9));
    CHECK_EQ(sized.size(), 8u);

    // Zero-size: no storage, empty views, resize only to zero.
    mdp::buffer none(size_t{ 0 });
    CHECK(none.empty());
    CHECK(none.data() == nullptr);
    CHECK(none.span().empty());
    CHECK(none.resize(0));
    CHECK(!none.resize(1));

    // Moved-from buffers are empty and reusable.
    mdp::buffer src2{ std::span<const std::byte>(src) };
    mdp::buffer dst{ std::move(src2) };
    CHECK(src2.empty() && src2.capacity() == 0); // NOLINT
    src2 = mdp::buffer(size_t{ 3 });
    CHECK_EQ(src2.size(), 3u);
    CHECK_EQ(dst.size(), 4u);

    auto shared = std::make_shared<const mdp::buffer>(std::span<const std::byte>(src));
    auto other = shared;
    CHECK_EQ(other->size(), 4u);
    CHECK_EQ(shared.use_count(), 2);
    return CHECK_RESULT();
}
