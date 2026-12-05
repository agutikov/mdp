#pragma once

/**
 * @file
 * mdp::buffer: owning, move-only block of raw bytes.
 *
 * Raw data (payloads, datagrams, serialized headers) is held in a buffer and
 * passed around as std::span<const std::byte> / std::span<std::byte> views;
 * std::vector holds elements, not raw data. All storage is obtained in the
 * constructors below, so that another allocation strategy can replace them in
 * one place. A payload shared between several transmissions is held as
 * std::shared_ptr<const mdp::buffer>.
 */

#include <algorithm>
#include <cstddef>
#include <memory>
#include <span>
#include <utility>

namespace mdp {

// NOLINTBEGIN(modernize-use-nodiscard): the declarations are part of the interface as published
// NOLINTNEXTLINE(cppcoreguidelines-special-member-functions): moved, not copied; the implicit destructor frees
class buffer
{
public:
    buffer() = default;

    /// A buffer of `size` bytes; the contents are not initialised.
    explicit buffer(size_t size) :
        // NOLINTNEXTLINE(modernize-avoid-c-arrays): the owned array of bytes (see data_)
        data_(size > 0 ? std::make_unique_for_overwrite<std::byte[]>(size) : nullptr), size_(size), capacity_(size)
    {
    }

    /// A buffer holding a copy of `bytes`: the one explicit copy.
    explicit buffer(std::span<const std::byte> bytes) : buffer(bytes.size())
    {
        if (!bytes.empty()) {
            std::ranges::copy(bytes, data_.get());
        }
    }

    buffer(buffer&& other) noexcept :
        data_(std::move(other.data_)), size_(std::exchange(other.size_, 0)), capacity_(std::exchange(other.capacity_, 0))
    {
    }

    buffer& operator=(buffer&& other) noexcept
    {
        if (this != &other) {
            data_ = std::move(other.data_);
            size_ = std::exchange(other.size_, 0);
            capacity_ = std::exchange(other.capacity_, 0);
        }
        return *this;
    }

    buffer(const buffer&) = delete;
    buffer& operator=(const buffer&) = delete;

    size_t size() const { return size_; }
    size_t capacity() const { return capacity_; }
    bool empty() const { return size_ == 0; }

    std::byte* data() { return data_.get(); }
    const std::byte* data() const { return data_.get(); }

    std::span<std::byte> span() { return { data_.get(), size_ }; }
    std::span<const std::byte> cspan() const { return { data_.get(), size_ }; }

    /// Changes the size within the capacity (no allocation); false if larger.
    bool resize(size_t n)
    {
        if (n > capacity_) {
            return false;
        }
        size_ = n;
        return true;
    }

private:
    // NOLINTNEXTLINE(modernize-avoid-c-arrays): an owned array of bytes whose size is known at run time
    std::unique_ptr<std::byte[]> data_;
    size_t size_ = 0;
    size_t capacity_ = 0;
};
// NOLINTEND(modernize-use-nodiscard)

} // namespace mdp
