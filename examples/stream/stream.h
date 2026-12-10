// The stream example: many messages of one datagram each, sent and received over the batch calls (mdp/batch.h), where the
// messages are written into and read from the library's own memory. The MDP use is in source.cc and sink.cc; the programs'
// main() functions (source_main.cc, sink_main.cc) only read the command line.
//
// Message n (counting from 0) begins with n as an 8-byte number. With `check` the rest of it is filled with words that
// follow from n (payload.h), and the sink verifies every word it receives.
#pragma once

#include "mdp/config.h"

#include <chrono>
#include <cstdint>

namespace stream {

struct delivered
{
    uint64_t messages = 0; // of those sent, how many were delivered
    uint64_t sent = 0;
};

struct received
{
    uint64_t messages = 0; // each number from 0 to count - 1 once
    uint64_t wrong = 0;    // repeated, out of range, too short, or with a word that is not what it should be
};

// Listens on cfg.listen, prints where, and takes views of the messages until each number from 0 to count - 1 has arrived
// once, or the source is silent for `idle`.
received sink(mdp::config cfg, uint64_t count, bool check, std::chrono::seconds idle);

// Sends the messages 0 to count - 1 to the sink and waits until each has an outcome.
delivered source(mdp::config cfg, const mdp::endpoint& to, uint64_t count, bool check);

} // namespace stream
