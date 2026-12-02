// mdp::buffer: ownership, copy from a span, resize within capacity.
#include "check.h"

#include "mdp/buffer.h"

#include <array>
#include <memory>
#include <type_traits>

static_assert(!std::is_copy_constructible_v<mdp::buffer>);
static_assert(!std::is_copy_assignable_v<mdp::buffer>);
static_assert(std::is_nothrow_move_constructible_v<mdp::buffer>);

int main()
{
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
