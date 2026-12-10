// The chat server: the MDP use of it is in server.cc, its command line in server_main.cc.
#pragma once

#include "mdp/config.h"

namespace chat {

// Listens on cfg.listen, prints where, and runs the room until SIGINT or SIGTERM. Throws when the context failed.
void serve(mdp::config cfg);

} // namespace chat
