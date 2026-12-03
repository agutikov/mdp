#pragma once

// Mutations for the tests of the verification: only in a build made with -Dmutations=true, which defines
// MDP_MUTATIONS (see src/mdp/mutation.h). The call sites are inside `#ifdef MDP_MUTATIONS`.
//
//   corrupt_after_crc   every 7th message has a byte of its fill changed after the checksum was computed

#ifdef MDP_MUTATIONS

#include <cstdlib>
#include <cstring>

namespace peer::mutation {

inline bool active(const char* name)
{
    const char* v = std::getenv("MDP_MUTATION");
    return v != nullptr && std::strcmp(v, name) == 0;
}

} // namespace peer::mutation

#endif
