// The blockfile server: one file mapped into memory, 4 KiB reads and writes of it for one client (protocol.h). Two
// implementations of serve(), one program each: server.cc over the batch calls and server_simple.cc over receive() and send().
// The command line is in server_main.cc, which is the same for both.
#pragma once

#include "mapped_file.h"

#include "mdp/config.h"

#include <cstdint>

namespace blockfile {

struct served
{
    uint64_t reads = 0;
    uint64_t writes = 0;
    uint64_t confirmations = 0; // messages that confirmed writes
    uint64_t refused = 0;
    uint64_t malformed = 0;
    uint64_t not_sent = 0; // replies that could not be sent or did not arrive
};

// Listens on cfg.listen, prints where, and serves the file to one client at a time until SIGINT or SIGTERM. Throws when the
// context failed. cfg.peer_heartbeat_timeout is how long all of a client's connections must be silent for the file to be free.
served serve(mdp::config cfg, mapped_file& file);

} // namespace blockfile
