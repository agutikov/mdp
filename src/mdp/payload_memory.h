#pragma once

// Where the payload of a message of one datagram waits: a message slot of its peer while it is to be sent or confirmed,
// a delivery block of the instance while the application has not taken it. Both are allocated while more are needed
// than ever before, and used again from then on.

#include "mdp/buffer.h"
#include "queue.h"

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

namespace mdp {

namespace payload_memory {

inline constexpr size_t line = 64; // slots and blocks start on one

inline size_t on_lines(size_t bytes)
{
    return (bytes + line - 1) / line * line;
}

// `bytes` of new memory that starts on a line, kept by `owner`.
inline std::byte* lines(std::vector<buffer>& owner, size_t bytes)
{
    owner.emplace_back(bytes + line);
    void* p = owner.back().data();
    size_t space = bytes + line;
    return static_cast<std::byte*>(std::align(line, bytes, p, space));
}

} // namespace payload_memory

// The slots of one peer, at most `most`. A slot is head room, where the header of its datagrams is written, and then
// the payload: what the kernel is handed is one run of bytes. The thread that queues a message (one at a time, holding
// the peer's producer lock) takes a slot; whoever holds the engine lock gives it back when the message has ended.
class message_slots
{
public:
    static constexpr size_t head_room = payload_memory::line; // the header goes into the end of it

    message_slots(size_t payload_bytes, size_t most) : stride_(head_room + payload_memory::on_lines(payload_bytes)), most_(most)
    {
    }

    // The producer: the payload area of a free slot, or null when `most` are out.
    std::byte* take()
    {
        if (std::byte* const* back = free_.front()) {
            std::byte* const slot = *back;
            free_.pop();
            return slot;
        }
        if (!returned_.empty()) {
            std::byte* const slot = returned_.back();
            returned_.pop_back();
            return slot;
        }
        if (left_ == 0) {
            if (made_ >= most_) {
                return nullptr;
            }
            // As many again as there are, within bounds: a peer that has few out has little.
            const size_t more = std::min(std::clamp(made_, first_chunk, largest_chunk), most_ - made_);
            next_ = payload_memory::lines(chunks_, more * stride_) + head_room;
            left_ = more;
            made_ += more;
        }
        left_--;
        return std::exchange(next_, next_ + stride_);
    }

    // The producer: a slot it took and put no message into.
    void put_back(std::byte* slot) { returned_.push_back(slot); }

    // The engine's side: the message in `slot` has ended. While datagrams of a round point into slots of this peer
    // (hold()), the slot is put aside: nothing may be written into it before the kernel has read it.
    void give(std::byte* slot)
    {
        if (held_) {
            aside_.push_back(slot);
        } else {
            free_.push(slot);
        }
    }

    // Datagrams of the round point into slots: the caller lets go after the round.
    void hold() { held_ = true; }

    // The datagrams of the round are with the kernel.
    void let_go()
    {
        held_ = false;
        for (std::byte* const slot : aside_) {
            free_.push(slot);
        }
        aside_.clear();
    }

private:
    static constexpr size_t first_chunk = 16;
    static constexpr size_t largest_chunk = 256;
    static constexpr size_t free_per_chunk = 64;

    const size_t stride_;
    const size_t most_;
    // The producer's.
    std::vector<buffer> chunks_;
    std::byte* next_ = nullptr;
    size_t left_ = 0; // slots of the last chunk never taken
    size_t made_ = 0;
    // From the engine's side to the producer.
    spsc_queue<std::byte*, free_per_chunk> free_;
    // The engine's side.
    std::vector<std::byte*> aside_;
    bool held_ = false;
    // The producer's, looked at only when free_ is empty: taken and given back unused. It is here so that the fields
    // above keep to their own lines.
    std::vector<std::byte*> returned_;
};

// The blocks of the delivery queue: messages of one datagram, packed in the order they arrive into chunks that hold
// `blocks_per_chunk` full ones. The queue is consumed in that order, so a chunk is free once a block of the next one
// has been read. Whoever holds the engine lock places; the consumers, one at a time, report what they have read.
class delivery_blocks
{
public:
    explicit delivery_blocks(size_t payload_bytes) : chunk_bytes_(blocks_per_chunk * payload_memory::on_lines(payload_bytes)) {}

    struct block
    {
        std::byte* data = nullptr;
        std::byte* chunk = nullptr; // what done() is told
    };

    // The engine's side: room for `bytes`, at most a payload.
    block place(size_t bytes)
    {
        const size_t need = payload_memory::on_lines(bytes);
        // Everything placed has been read: the head of the chunk is the memory touched last.
        if (read_.load(std::memory_order_acquire) == placed_) {
            used_ = 0;
        }
        if (current_ == nullptr || used_ + need > chunk_bytes_) {
            if (std::byte* const* back = free_.front()) {
                current_ = *back;
                free_.pop();
            } else {
                current_ = payload_memory::lines(chunks_, chunk_bytes_);
            }
            used_ = 0;
        }
        placed_++;
        const size_t at = std::exchange(used_, used_ + need);
        return { .data = current_ + at, .chunk = current_ };
    }

    // A consumer has read the oldest block that was not read, which is in `chunk`.
    void done(std::byte* chunk)
    {
        if (chunk != reading_) {
            if (reading_ != nullptr) {
                free_.push(reading_);
            }
            reading_ = chunk;
        }
        read_.store(++read_local_, std::memory_order_release);
    }

private:
    static constexpr size_t blocks_per_chunk = 64;
    static constexpr size_t free_per_chunk = 64;

    const size_t chunk_bytes_;
    // The engine's.
    std::vector<buffer> chunks_;
    std::byte* current_ = nullptr;
    size_t used_ = 0;
    uint64_t placed_ = 0;
    // The consumers'.
    std::byte* reading_ = nullptr;
    uint64_t read_local_ = 0;
    std::atomic<uint64_t> read_{ 0 };
    spsc_queue<std::byte*, free_per_chunk> free_; // emptied chunks, back to the engine
};

} // namespace mdp
