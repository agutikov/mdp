#pragma once

// Mutations, deliberate defects for testing the tools that verify runs: only in a build made with -Dmutations=true, which
// defines MDP_MUTATIONS. Each call site is inside `#ifdef MDP_MUTATIONS`, so the default build contains no mutation code and no
// mutation name. A mutation is switched on by the environment variable MDP_MUTATION naming it; with the variable unset the
// mutation build behaves like the default.
//
//   skip_dedup    a data message that was received before is delivered again
//   leak_buffer   a buffer the size of the message is allocated and never freed, per message delivered
//   stall_drain   the confirmation of every 100th message is not reported to the application
//   copy_on_commit  commit_message() copies the blocks of a message of several blocks once more (counted as a copy in)
//   swap_blocks     take() lists the first two blocks of a message of several blocks in each other's place
//   early_give_back take() gives the blocks of a message of several blocks back to the pool as it hands the view out

#ifdef MDP_MUTATIONS

#include <cstdlib>
#include <cstring>

namespace mdp::mutation {

inline bool active(const char* name)
{
    const char* v = std::getenv("MDP_MUTATION");
    return v != nullptr && std::strcmp(v, name) == 0;
}

} // namespace mdp::mutation

#endif
