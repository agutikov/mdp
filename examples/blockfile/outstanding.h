// The requests sent and not answered (boilerplate, no MDP call): found by the id the library gave the request. Ids follow one
// another, so the requests are a window of them in a ring, and nothing is allocated for one.
#pragma once

#include "mdp/messages.h"

#include <bit>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace blockfile {

using steady = std::chrono::steady_clock;

class outstanding
{
public:
    struct operation
    {
        bool read = false;
        uint64_t block = 0;
        steady::time_point sent;
    };

    explicit outstanding(size_t depth) : ring_(std::bit_ceil(depth * 2)), live_(ring_.size(), false) {}

    size_t size() const { return count_; }

    // How many more requests the window holds: fewer than the ring while the oldest still waits.
    size_t room() const { return ring_.size() - (next_ - oldest_); }

    void add(mdp::msg_id id, const operation& op)
    {
        if (count_ == 0) {
            oldest_ = id;
        }
        ring_[id % ring_.size()] = op;
        live_[id % ring_.size()] = true;
        next_ = id + 1;
        count_++;
    }

    // The request `id` and its removal; nullptr when it is not waiting.
    const operation* remove(mdp::msg_id id)
    {
        if (id < oldest_ || id >= next_ || !live_[id % ring_.size()]) {
            return nullptr;
        }
        live_[id % ring_.size()] = false;
        count_--;
        const operation* op = &ring_[id % ring_.size()];
        while (oldest_ < next_ && !live_[oldest_ % ring_.size()]) {
            oldest_++;
        }
        return op; // valid until the next add()
    }

private:
    std::vector<operation> ring_;
    std::vector<bool> live_;
    mdp::msg_id oldest_ = 0;
    mdp::msg_id next_ = 0;
    size_t count_ = 0;
};

} // namespace blockfile
