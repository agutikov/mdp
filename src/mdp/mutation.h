#pragma once

// Mutations for the tests of the verification: only in a build made with -Dmutations=true, which defines
// MDP_MUTATIONS. Each call site is inside `#ifdef MDP_MUTATIONS`, so the default build contains no mutation code
// and no mutation name (tools/check_no_mutations.sh fails the gate otherwise). A mutation is switched on by the
// environment variable MDP_MUTATION naming it; with the variable unset the mutation build behaves like the default.
//
//   skip_dedup    a data message that was received before is delivered again
//   leak_buffer   a buffer the size of the message is allocated and never freed, per message delivered
//   stall_drain   the confirmation of every 100th message is not reported to the application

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
