// The filecopy example: a file sent as messages of 1 MiB, each of several blocks (mdp/batch.h). The source reads the file
// into the blocks it claimed, the sink writes the blocks it was given to the file, and the library copies nothing of the
// payload but the placement of each received datagram into a block (statistics `copies`). The MDP use is in source.cc and
// sink.cc; the programs' main() functions (source_main.cc, sink_main.cc) only read the command line.
//
// Message n (counting from 1, as the library numbers them) holds the bytes from (n - 1) MiB of the file on, so the sink
// writes it where its number says, whatever the order in which messages arrive.
#pragma once

#include "mdp/config.h"

#include <cstdint>
#include <string>

namespace filecopy {

inline constexpr uint64_t message_bytes = uint64_t{ 1 } << 20U;

struct sent
{
    uint64_t delivered = 0; // messages
    uint64_t messages = 0;
    uint64_t bytes = 0; // of the file
};

struct written
{
    uint64_t messages = 0;
    uint64_t wrong = 0; // repeated, out of range, or of the wrong size
};

// Sends the file at `path` to `sink` and waits until every message has an outcome.
sent source(mdp::config cfg, const mdp::endpoint& sink, const std::string& path);

// Listens on cfg.listen, prints where, and writes the `bytes` of the file at `path` from the messages that arrive, until
// every one has, or the source is silent for 10 s.
written sink(mdp::config cfg, const std::string& path, uint64_t bytes);

} // namespace filecopy
