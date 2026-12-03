#pragma once

// The series of mdp_peer: the samples of sampler.h with the library's gauges.

#include "sampler.h"

#include "mdp/stats.h"

#include <cstdint>
#include <vector>

namespace peer {

class series_recorder : public sample_buffer
{
public:
    // Takes a sample now.
    void take(uint64_t progress, const mdp::stats& st);
};

} // namespace peer
