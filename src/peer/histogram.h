#pragma once

// A log-linear histogram of non-negative values (nanoseconds): 8 sub-buckets
// per power of two, so a percentile is exact to about 12%. One writer thread;
// read after it has stopped.

#include <array>
#include <bit>
#include <cstdint>

namespace peer {

class histogram
{
public:
    void record(uint64_t v)
    {
        count_++;
        sum_ += static_cast<double>(v);
        if (v > max_) {
            max_ = v;
        }
        buckets_[index(v)]++;
    }

    uint64_t count() const { return count_; }
    uint64_t max() const { return max_; }
    double mean() const { return count_ ? sum_ / static_cast<double>(count_) : 0; }

    // Upper bound of the bucket holding the q-quantile (0..1); the maximum for q = 1.
    uint64_t quantile(double q) const
    {
        if (count_ == 0) {
            return 0;
        }
        uint64_t rank = static_cast<uint64_t>(q * static_cast<double>(count_));
        if (rank >= count_) {
            return max_;
        }
        uint64_t seen = 0;
        for (size_t i = 0; i < buckets_.size(); i++) {
            seen += buckets_[i];
            if (seen > rank) {
                uint64_t upper = upper_bound(i);
                return upper < max_ ? upper : max_;
            }
        }
        return max_;
    }

private:
    static size_t index(uint64_t v)
    {
        if (v < 8) {
            return static_cast<size_t>(v);
        }
        int log = 63 - std::countl_zero(v);
        return static_cast<size_t>((log - 2) * 8 + static_cast<int>((v >> (log - 3)) & 7));
    }

    static uint64_t upper_bound(size_t i)
    {
        if (i < 8) {
            return i;
        }
        int log = static_cast<int>(i / 8) + 2;
        uint64_t sub = i % 8;
        return ((8 + sub + 1) << (log - 3)) - 1;
    }

    std::array<uint64_t, 64 * 8> buckets_{};
    uint64_t count_ = 0, max_ = 0;
    double sum_ = 0;
};

} // namespace peer
