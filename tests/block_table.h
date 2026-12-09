#pragma once

// Tests of a receiver window that stands alone: what it delivers is a table of blocks, and a test that wants the message as
// bytes takes it through `by_buffer`.

#include "mdp/buffer.h"
#include "receiver_window.h"

#include <cstddef>
#include <cstring>
#include <functional>
#include <memory_resource>
#include <utility>

namespace test {

// A deliver_fn made of a function of the complete message's bytes: the message is gathered into a buffer and offered to `f`;
// when `f` takes it (returns true) the blocks go back, as the application's release() gives them back, and when it does not the
// window keeps them. The window has no region: its blocks come from the heap, its table from `large`.
class by_buffer
{
public:
    by_buffer(std::function<bool(mdp::buffer&)> f,
              size_t block_size,
              std::pmr::memory_resource* large = std::pmr::get_default_resource()) :
        f_(std::move(f)), block_size_(block_size), large_(large)
    {
    }

    bool operator()(mdp::receiver_window::block_table& t) const
    {
        mdp::buffer whole(t.total);
        for (uint32_t b = 0; b < t.count; b++) {
            const size_t offset = static_cast<size_t>(b) * block_size_;
            std::memcpy(whole.data() + offset, t.blocks[b], std::min<size_t>(block_size_, t.total - offset));
        }
        if (!f_(whole)) {
            return false;
        }
        for (uint32_t b = 0; b < t.count; b++) {
            delete[] t.blocks[b];
        }
        large_->deallocate(t.blocks, t.count * sizeof(std::byte*), alignof(std::byte*));
        t.blocks = nullptr;
        return true;
    }

private:
    std::function<bool(mdp::buffer&)> f_;
    size_t block_size_;
    std::pmr::memory_resource* large_;
};

} // namespace test
