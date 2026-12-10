// The echo example: the smallest server and client MDP can be used for, on the calls of mdp/context.h that need no more
// than a span of bytes: send() and receive(). The MDP use is in server.cc and client.cc; the programs' main() functions
// (server_main.cc, client_main.cc) only read the command line.
#pragma once

#include "mdp/config.h"

namespace echo {

struct served
{
    long echoed = 0;
    bool failed = false; // the context failed (the socket, for one)
};

// Listens on cfg.listen, prints where, and sends every message back to the peer it came from, until `limit` messages have
// been echoed (a negative limit: until SIGINT or SIGTERM).
served serve(mdp::config cfg, long limit);

// Sends `count` messages to the server one at a time and waits for each to come back. Returns how many were echoed.
int ask(mdp::config cfg, const mdp::endpoint& server, int count);

} // namespace echo
