#pragma once

/**
 * @file
 * mdp::buffer: owning, move-only block of raw bytes.
 *
 * Raw data (payloads, datagrams, serialized headers) is held in a buffer and
 * passed around as std::span<const std::byte> / std::span<std::byte> views;
 * std::vector holds elements, not raw data. All storage is obtained in the
 * constructors below, so that another allocation strategy can replace them in
 * one place: a buffer made from a std::pmr::memory_resource gives its bytes back
 * to it. A payload shared between several transmissions is held as
 * std::shared_ptr<const mdp::buffer>.
 */

#include <algorithm>
#include <cstddef>
#include <memory>
#include <memory_resource>
#include <span>
#include <utility>

namespace mdp {

// NOLINTBEGIN(modernize-use-nodiscard): the declarations are part of the interface as published
class buffer
{
public:
    buffer() = default;

    /// A buffer of `size` bytes; the contents are not initialised.
    explicit buffer(size_t size) :
        // NOLINTNEXTLINE(cppcoreguidelines-owning-memory): owned here, given back by the destructor
        data_(size > 0 ? new std::byte[size] : nullptr), size_(size), capacity_(size)
    {
    }

    /// A buffer of `size` bytes from `from`, which it gives them back to; the contents are not initialised.
    /// Throws what `from` throws (std::bad_alloc) when it has no room.
    buffer(size_t size, std::pmr::memory_resource& from) :
        data_(size > 0 ? static_cast<std::byte*>(from.allocate(size, alignof(std::byte))) : nullptr),
        from_(size > 0 ? &from : nullptr), size_(size), capacity_(size)
    {
    }

    /// A buffer holding a copy of `bytes`: the one explicit copy.
    explicit buffer(std::span<const std::byte> bytes) : buffer(bytes.size())
    {
        if (!bytes.empty()) {
            std::ranges::copy(bytes, data_);
        }
    }

    /// The same, in memory of `from`.
    buffer(std::span<const std::byte> bytes, std::pmr::memory_resource& from) : buffer(bytes.size(), from)
    {
        if (!bytes.empty()) {
            std::ranges::copy(bytes, data_);
        }
    }

    buffer(buffer&& other) noexcept :
        data_(std::exchange(other.data_, nullptr)), from_(std::exchange(other.from_, nullptr)),
        size_(std::exchange(other.size_, 0)), capacity_(std::exchange(other.capacity_, 0))
    {
    }

    buffer& operator=(buffer&& other) noexcept
    {
        if (this != &other) {
            give_back();
            data_ = std::exchange(other.data_, nullptr);
            from_ = std::exchange(other.from_, nullptr);
            size_ = std::exchange(other.size_, 0);
            capacity_ = std::exchange(other.capacity_, 0);
        }
        return *this;
    }

    buffer(const buffer&) = delete;
    buffer& operator=(const buffer&) = delete;

    ~buffer() { give_back(); }

    size_t size() const { return size_; }
    size_t capacity() const { return capacity_; }
    bool empty() const { return size_ == 0; }

    std::byte* data() { return data_; }
    const std::byte* data() const { return data_; }

    std::span<std::byte> span() { return { data_, size_ }; }
    std::span<const std::byte> cspan() const { return { data_, size_ }; }

    /// Changes the size within the capacity (no allocation); false if larger.
    bool resize(size_t n)
    {
        if (n > capacity_) {
            return false;
        }
        size_ = n;
        return true;
    }

protected:
    /// A buffer that has a size and no bytes: the base of a message whose bytes are kept elsewhere (src/mdp/block_list.h).
    struct no_bytes_t
    {
    };
    buffer(no_bytes_t /*tag*/, size_t size) : size_(size), capacity_(size) {}

private:
    // The bytes go back to where they came from: a memory resource, or the heap (no resource). The capacity is the size
    // they were obtained with.
    void give_back() noexcept
    {
        if (from_ != nullptr) {
            from_->deallocate(data_, capacity_, alignof(std::byte));
        } else {
            delete[] data_; // NOLINT(cppcoreguidelines-owning-memory): the pointer was made by new[] in this class
        }
    }

    std::byte* data_ = nullptr;
    std::pmr::memory_resource* from_ = nullptr; // null: the heap
    size_t size_ = 0;
    size_t capacity_ = 0;
};
// NOLINTEND(modernize-use-nodiscard)

} // namespace mdp
