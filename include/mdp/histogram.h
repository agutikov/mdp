#pragma once

/**
 * @file
 * Log-linear histograms of non-negative integers (nanoseconds, in the library's
 * latency statistics), with fixed memory: 512 buckets of 8 bytes (4 KiB) whatever
 * the number of samples.
 *
 * Buckets. A value below 8 has a bucket of its own. A larger value v with
 * 2^k <= v < 2^(k+1) falls into one of the 8 equal sub-buckets of that power of
 * two, so a bucket spans at most one eighth of its lower bound.
 *
 * Percentiles. quantile(q) of n samples is the upper bound of the bucket that
 * holds the sample of rank floor(q * n) in sorted order (rank n is the maximum),
 * never above the exact maximum, which is kept separately. Therefore, for a
 * sample x of that rank,
 *
 *     x <= quantile(q) < 9/8 * x      (x >= 8),    quantile(q) == x   (x < 8),
 *
 * the estimate never undershoots and overshoots by less than 12.5 %; percentiles
 * do not decrease with q; the maximum and the sum are exact.
 *
 * histogram is for one writer thread. concurrent_histogram may be recorded to by
 * any number of threads (relaxed atomics, no locks, no allocation) and read at any
 * time with snapshot(); a snapshot taken while writers run is not an instant (its
 * count is the sum of the buckets it read, its maximum is never below a sample it
 * counted), after the writers stopped it is exact.
 */

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace mdp {

namespace histogram_layout {

inline constexpr size_t sub_bucket_bits = 3; // 8 sub-buckets per power of two
inline constexpr size_t buckets = (size_t{ 1 } << sub_bucket_bits) * std::numeric_limits<uint64_t>::digits;

constexpr size_t index(uint64_t v)
{
    constexpr size_t per_power = size_t{ 1 } << sub_bucket_bits;
    if (v < per_power) {
        return static_cast<size_t>(v);
    }
    const auto log = static_cast<size_t>(std::bit_width(v)) - 1;
    return ((log - sub_bucket_bits + 1) * per_power) + static_cast<size_t>((v >> (log - sub_bucket_bits)) & (per_power - 1));
}

// The largest value that falls into bucket `i`.
constexpr uint64_t upper_bound(size_t i)
{
    constexpr size_t per_power = size_t{ 1 } << sub_bucket_bits;
    if (i < per_power) {
        return i;
    }
    const size_t log = (i / per_power) + sub_bucket_bits - 1;
    const uint64_t sub = i % per_power;
    return ((per_power + sub + 1) << (log - sub_bucket_bits)) - 1;
}

} // namespace histogram_layout

// NOLINTBEGIN(modernize-use-nodiscard): the declarations are part of the interface as published
class histogram
{
public:
    void record(uint64_t v)
    {
        count_++;
        sum_ += v;
        max_ = std::max(max_, v);
        buckets_[histogram_layout::index(v)]++;
    }

    uint64_t count() const { return count_; }
    uint64_t max() const { return max_; }
    uint64_t sum() const { return sum_; }
    double mean() const { return count_ != 0 ? static_cast<double>(sum_) / static_cast<double>(count_) : 0; }

    // Upper bound of the bucket holding the q-quantile (0..1); the maximum for q = 1.
    uint64_t quantile(double q) const
    {
        if (count_ == 0) {
            return 0;
        }
        const auto rank = static_cast<uint64_t>(q * static_cast<double>(count_));
        if (rank >= count_) {
            return max_;
        }
        uint64_t seen = 0;
        for (size_t i = 0; i < buckets_.size(); i++) {
            seen += buckets_[i];
            if (seen > rank) {
                const uint64_t upper = histogram_layout::upper_bound(i);
                return upper < max_ ? upper : max_;
            }
        }
        return max_;
    }

private:
    friend class concurrent_histogram;

    std::array<uint64_t, histogram_layout::buckets> buckets_{};
    uint64_t count_ = 0, max_ = 0, sum_ = 0;
};
// NOLINTEND(modernize-use-nodiscard)

// NOLINTBEGIN(modernize-use-nodiscard): the declarations are part of the interface as published
class concurrent_histogram
{
public:
    void record(uint64_t v)
    {
        // The sum and the maximum first, the bucket last: a reader that counts a sample
        // in its bucket finds it in the sum and in the maximum too.
        sum_.fetch_add(v, std::memory_order_relaxed);
        uint64_t m = max_.load(std::memory_order_relaxed);
        while (v > m && !max_.compare_exchange_weak(m, v, std::memory_order_relaxed)) {
        }
        buckets_[histogram_layout::index(v)].fetch_add(1, std::memory_order_relaxed);
    }

    // A plain copy: the buckets first, then the sum and the maximum.
    histogram snapshot() const
    {
        histogram h;
        for (size_t i = 0; i < buckets_.size(); i++) {
            const uint64_t n = buckets_[i].load(std::memory_order_relaxed);
            h.buckets_[i] = n;
            h.count_ += n;
        }
        h.sum_ = sum_.load(std::memory_order_relaxed);
        h.max_ = max_.load(std::memory_order_relaxed);
        return h;
    }

private:
    std::array<std::atomic<uint64_t>, histogram_layout::buckets> buckets_{};
    std::atomic<uint64_t> sum_{ 0 };
    std::atomic<uint64_t> max_{ 0 };
};
// NOLINTEND(modernize-use-nodiscard)

} // namespace mdp
