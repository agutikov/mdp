// The blockfile client and its load: random 4 KiB reads and writes of the server's file, a fixed number outstanding on each
// connection. The MDP use is in client.cc; the command line, the threads and the report are in client_main.cc.
#pragma once

#include "latencies.h"
#include "outstanding.h"

#include "mdp/config.h"

#include <chrono>
#include <cstdint>
#include <latch>
#include <string>

namespace blockfile {

struct load_options
{
    std::string ip;
    std::string port;
    std::string local = "0.0.0.0";
    unsigned depth = 128;
    unsigned read_percent = 70;
    unsigned seconds = 10;
    uint64_t ops = 0;  // per connection; 0: run for `seconds`
    uint64_t span = 0; // blocks 0 .. span - 1; 0: the whole file
    uint64_t seed = 1;
    bool check = false; // every block read must hold what this client writes to that block number, or zeros
};

// What one connection did.
struct result
{
    latencies reads;
    latencies writes;
    uint64_t confirmations = 0;
    uint64_t error_replies = 0;
    uint64_t unanswered = 0;
    uint64_t never_written = 0; // checked blocks that were zeros
    uint64_t wrong = 0;
    uint64_t file_blocks = 0;
    steady::time_point started;
    steady::time_point ended;
    std::string error;
};

// One connection, a context of its own (a UDP port of its own): asks the server for the size of the file, arrives at `ready`
// (the load of all connections starts together), and then keeps `opt.depth` requests outstanding until the time or the
// operations are done. `index` makes its random choices its own. Nothing is thrown: a failure is in out.error, and `ready` is
// counted down in any case.
void run_connection(mdp::config cfg, const load_options& opt, unsigned index, std::latch& ready, result& out);

} // namespace blockfile
