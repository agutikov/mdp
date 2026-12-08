#pragma once

/**
 * @file
 * A seeded packet filter for config::filter: loss, duplication, reordering and
 * delay without privileges. Off unless installed.
 *
 * Every datagram, in each direction, is judged in turn with its own random
 * stream (seed and direction), so that the sequence of verdicts of a direction
 * depends on the seed and on the number of datagrams that direction has seen,
 * not on how the datagrams of the two directions interleave.
 */

#include "mdp/config.h"

#include <chrono>
#include <cstdint>
#include <memory>
#include <vector>

namespace mdp {

// What a scripted rule does to the datagrams it selects.
// NOLINTNEXTLINE(performance-enum-size): the type of the enum is part of the interface
enum class fault_action
{
    drop,
    duplicate, // a copy follows the original after `delay`
    delay,     // the datagram is held back by `delay` (it arrives behind the ones sent meanwhile)
};

// A scripted fault: deterministic, chosen by position. The data datagrams of one direction (service
// datagrams, confirmations and heartbeats, are not counted) are numbered from 1 in the order the filter
// sees them; the rule applies to the datagram at position p when p >= first and
//     (p - first) < count                         (period 0: one run of `count` datagrams), or
//     (p - first) % period < count                (a run of `count` every `period` datagrams).
// Single drop: {drop, first = n}. Burst of k: {drop, first = n, count = k}. Every n-th: {drop, first = n,
// period = n}. Duplicate every n-th: {duplicate, first = n, period = n}. Datagrams held back by `delay`
// arrive behind the ones sent within that time: a reorder window.
struct fault_rule
{
    fault_action action = fault_action::drop;
    uint64_t first = 1;
    uint64_t count = 1;
    uint64_t period = 0;
    std::chrono::microseconds delay{ 0 };
};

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
    std::chrono::microseconds max_reorder_delay{ 5000 }; // NOLINT(cppcoreguidelines-avoid-magic-numbers): the default

    // Probability that one random bit of a datagram's payload part (after the
    // header) is flipped; see filter_verdict::corrupt_bit. Only datagrams of at
    // least corrupt_min_size bytes are candidates (confirmations are short, so
    // a size above them keeps the corruption on data; with checksum=off a
    // flipped confirmation can be believed). No random number is drawn while
    // the probability is 0, so the other verdicts of a seed do not depend on it.
    double tx_corrupt = 0;
    double rx_corrupt = 0;
    size_t corrupt_min_size = 0;

    // Scripted faults of each direction (see fault_rule), applied on top of the random ones; a datagram
    // that a rule drops is not judged further, and no random number is drawn for it.
    std::vector<fault_rule> tx_script;
    std::vector<fault_rule> rx_script;

    // An outage: every datagram of the direction, of any class, is dropped from the moment the filter
    // sees the first data datagram of the direction for this long (0: none).
    std::chrono::microseconds tx_outage{ 0 };
    std::chrono::microseconds rx_outage{ 0 };

    // Added to every datagram.
    std::chrono::microseconds delay{ 0 };

    // A duplicate follows its original by a random time in 0 .. this.
    std::chrono::microseconds max_duplicate_gap{ 2000 }; // NOLINT(cppcoreguidelines-avoid-magic-numbers): the default
};

// Counts of what the filter decided (all directions), readable while it runs.
struct loss_filter_counts
{
    uint64_t seen = 0;
    uint64_t dropped = 0;
    uint64_t duplicated = 0;
    uint64_t delayed = 0;
    uint64_t corrupted = 0;

    // When the filter dropped its first and its last datagram, in nanoseconds of std::chrono::steady_clock
    // since its epoch (0: none dropped).
    int64_t first_drop_ns = 0;
    int64_t last_drop_ns = 0;
};

// NOLINTBEGIN(modernize-use-nodiscard): the declarations are part of the interface as published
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
// NOLINTEND(modernize-use-nodiscard)

} // namespace mdp
