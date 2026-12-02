#pragma once

/**
 * @file
 * A seeded packet filter for config::filter: loss, duplication, reordering and
 * delay without privileges. Off unless installed.
 *
 * Every datagram, in each direction, is judged in turn with its own random
 * stream (seed and direction), so that the sequence of verdicts of a direction
 * depends on the seed and on the number of datagrams that direction has seen,
 * not on how the two library threads interleave.
 */

#include "mdp/config.h"

#include <chrono>
#include <cstdint>
#include <memory>

namespace mdp {

struct loss_filter_config
{
    uint64_t seed = 1;

    // Per datagram probabilities (0..1); the rx_ values apply to datagrams the
    // instance receives, the tx_ values to those it sends.
    double tx_drop = 0;
    double rx_drop = 0;
    double tx_duplicate = 0;
    double rx_duplicate = 0;

    // Probability that a datagram is held back by a random time in
    // 1 microsecond .. max_reorder_delay, which reorders it behind later ones.
    double tx_reorder = 0;
    double rx_reorder = 0;
    std::chrono::microseconds max_reorder_delay{ 5000 };

    // Probability that one random bit of a datagram's payload part (after the
    // header) is flipped; see filter_verdict::corrupt_bit. Only datagrams of at
    // least corrupt_min_size bytes are candidates (confirmations are short, so
    // a size above them keeps the corruption on data; with checksum=off a
    // flipped confirmation can be believed). No random number is drawn while
    // the probability is 0, so the other verdicts of a seed do not depend on it.
    double tx_corrupt = 0;
    double rx_corrupt = 0;
    size_t corrupt_min_size = 0;

    // Added to every datagram.
    std::chrono::microseconds delay{ 0 };

    // A duplicate follows its original by a random time in 0 .. this.
    std::chrono::microseconds max_duplicate_gap{ 2000 };
};

// Counts of what the filter decided (all directions), readable while it runs.
struct loss_filter_counts
{
    uint64_t seen = 0;
    uint64_t dropped = 0;
    uint64_t duplicated = 0;
    uint64_t delayed = 0;
    uint64_t corrupted = 0;
};

class loss_filter
{
public:
    explicit loss_filter(const loss_filter_config& cfg);

    // The hook for config::filter. Copies of it share the state of this object.
    packet_filter hook() const;

    loss_filter_counts tx_counts() const;
    loss_filter_counts rx_counts() const;

private:
    struct state;
    std::shared_ptr<state> st_;
};

} // namespace mdp
