#pragma once

// The blocks of one message of several datagrams that is to be sent: where the bytes of the message are, in index order.
// The block pool is the library's memory (memory.h); the application writes the message into the blocks (claim_message()), or
// send() copies it in, and the engine hands them to the kernel as they are: every transmission of a block, the first and
// those that follow, reads the same block.
//
// A list is held by the pending record of its message and by every datagram of a round that points into one of its
// blocks; it gives its blocks back to the pool when the last of them is gone, so a block is never free while a datagram that
// points into it has not been given to the kernel. It is a `buffer` that has a size and no bytes, so that the sender's window
// keeps it as it keeps any payload.

#include "mdp/batch.h"
#include "mdp/buffer.h"
#include "blocks.h"
#include "memory.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <memory_resource>
#include <span>

namespace mdp {

class block_list final : public buffer
{
public:
    enum class made : uint8_t
    {
        ok,
        no_blocks,  // the pool has not the blocks for this peer now
        no_records, // the heap of the records has no room
    };

    // A list of the blocks of `bytes` (more than one block of the pool), `who` being the peer that holds them. With `spans`
    // the writable view of each block (claim_message()) is made too. `keep` is held until the list is gone: the owner of the
    // memory the blocks are in, and of the peer.
    static made make(std::shared_ptr<block_list>& out,
                     block_source& pool,
                     std::pmr::memory_resource& records,
                     size_t who,
                     uint64_t bytes,
                     bool spans,
                     std::shared_ptr<void> keep)
    {
        try {
            out = std::allocate_shared<block_list>(std::pmr::polymorphic_allocator<block_list>(&records),
                                                   token{},
                                                   pool,
                                                   records,
                                                   who,
                                                   bytes,
                                                   spans,
                                                   std::move(keep));
        } catch (const std::bad_alloc&) {
            return made::no_records;
        }
        if (!out->fill()) {
            out.reset();
            return made::no_blocks;
        }
        return made::ok;
    }

    ~block_list()
    {
        if (taken_) {
            pool_.give(table_, count_, who_);
        }
        if (table_ != nullptr) {
            records_.deallocate(table_, allocated_ * sizeof(std::byte*), alignof(std::byte*));
        }
        if (spans_ != nullptr) {
            records_.deallocate(spans_, allocated_ * sizeof(block_span), alignof(block_span));
        }
    }
    block_list(const block_list&) = delete;
    block_list& operator=(const block_list&) = delete;
    block_list(block_list&&) = delete;
    block_list& operator=(block_list&&) = delete;

    [[nodiscard]] size_t count() const { return count_; }
    [[nodiscard]] std::byte* block(size_t b) const { return table_[b]; }
    [[nodiscard]] std::span<std::byte* const> blocks() const { return { table_, count_ }; }
    // Bytes of the message in block `b`.
    [[nodiscard]] size_t length_of(size_t b) const { return blocks::block_length(size(), pool_.block_bytes(), b); }
    // The writable view of each block (only for a list made with `spans`).
    [[nodiscard]] std::span<const block_span> spans() const { return { spans_, count_ }; }

    // The message is `bytes` (at most what it was): the blocks it does not need go back to the pool at once.
    void shrink(uint64_t bytes)
    {
        const size_t keep = static_cast<size_t>(blocks::block_count(bytes, pool_.block_bytes()));
        if (keep < count_) {
            pool_.give(table_ + keep, count_ - keep, who_);
            count_ = keep;
        }
        resize(bytes);
        for (size_t b = 0; spans_ != nullptr && b < count_; b++) {
            spans_[b].size = static_cast<uint32_t>(length_of(b));
        }
    }

    struct token
    {
    };
    block_list(token /*tag*/,
               block_source& pool,
               std::pmr::memory_resource& records,
               size_t who,
               uint64_t bytes,
               bool with_spans,
               std::shared_ptr<void> keep) :
        buffer(no_bytes_t{}, static_cast<size_t>(bytes)),
        pool_(pool), records_(records), who_(who),
        count_(static_cast<size_t>(blocks::block_count(bytes, pool.block_bytes()))), allocated_(count_), keep_(std::move(keep))
    {
        table_ = static_cast<std::byte**>(records.allocate(allocated_ * sizeof(std::byte*), alignof(std::byte*)));
        if (with_spans) {
            try {
                spans_ = static_cast<block_span*>(records.allocate(allocated_ * sizeof(block_span), alignof(block_span)));
            } catch (...) {
                records.deallocate(table_, allocated_ * sizeof(std::byte*), alignof(std::byte*));
                throw;
            }
        }
    }

private:
    // Takes the blocks; false (and none is held) when the pool has not got them.
    bool fill()
    {
        if (!pool_.take(table_, count_, who_)) {
            return false;
        }
        taken_ = true;
        for (size_t b = 0; spans_ != nullptr && b < count_; b++) {
            spans_[b] = { .data = table_[b], .size = static_cast<uint32_t>(length_of(b)) };
        }
        return true;
    }

    block_source& pool_;
    std::pmr::memory_resource& records_;
    const size_t who_;
    size_t count_;
    const size_t allocated_;
    std::shared_ptr<void> keep_;
    std::byte** table_ = nullptr;
    block_span* spans_ = nullptr;
    bool taken_ = false;
};

} // namespace mdp
