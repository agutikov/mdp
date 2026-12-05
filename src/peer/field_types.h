#pragma once

// The member types that the type letters of the field tables of summary.h and verdicts.h stand for.

#include <cstdint>
#include <string>

// NOLINTBEGIN(cppcoreguidelines-macro-usage): pasted to the type letter of a row of a field table, which the generator
// of the schema reads
#define MDP_FIELD_u uint64_t
#define MDP_FIELD_d double
#define MDP_FIELD_s std::string
#define MDP_FIELD_b bool
// NOLINTEND(cppcoreguidelines-macro-usage)
