// Latencies of the client's load (boilerplate, no MDP call apart from the layout of the library's histogram): microseconds
// counted in the bins of mdp/histogram.h, so that nothing is allocated for a sample. A percentile is the upper bound of its
// bin, at most 12.5 % above the sample. The library's own histogram cannot be added to another one, and the connections' are.
#pragma once

#include "mdp/histogram.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace blockfile {

class latencies
{
public:
    void record(uint64_t us)
    {
        bins_[mdp::histogram_layout::index(us)]++;
        count_++;
    }

    void add(const latencies& other)
    {
        for (size_t i = 0; i < bins_.size(); i++) {
            bins_[i] += other.bins_[i];
        }
        count_ += other.count_;
    }

    uint64_t count() const { return count_; }

    uint64_t percentile(uint64_t p) const
    {
        uint64_t seen = 0;
        for (size_t i = 0; i < bins_.size(); i++) {
            seen += bins_[i];
            if (count_ != 0 && seen > (count_ - 1) * p / 100) {
                return mdp::histogram_layout::upper_bound(i);
            }
        }
        return 0;
    }

private:
    std::array<uint64_t, mdp::histogram_layout::buckets> bins_{};
    uint64_t count_ = 0;
};

} // namespace blockfile
