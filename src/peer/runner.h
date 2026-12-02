#pragma once

// One run of mdp_peer: starts a context, generates the load, receives and
// verifies, drains and reports.

#include "options.h"

namespace peer {

// Runs to the end; returns the process exit status (0: clean and drained, 1:
// verification found a problem or the drain did not complete, 2: usage or
// setup error).
int run(const options& opt);

} // namespace peer
