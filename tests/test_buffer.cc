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

    auto shared = std::make_shared<const mdp::buffer>(std::span<const std::byte>(src));
    auto other = shared;
    CHECK_EQ(other->size(), 4u);
    CHECK_EQ(shared.use_count(), 2);
    return CHECK_RESULT();
}
