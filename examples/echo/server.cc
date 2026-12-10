// The MDP use of the echo server: a context, receive() and send().
#include "echo.h"

#include "run.h"

#include "mdp/context.h"

#include <chrono>
#include <thread>
#include <vector>

namespace echo {

served serve(mdp::config cfg, long limit)
{
    // The configuration (the address to listen on, the log level, the memory) came from the command line; the defaults of
    // the library do for the rest.
    mdp::context ctx(cfg);
    ctx.start(); // binds the socket and starts the context's thread
    example::announce("echo server", ctx);

    served result;
    std::vector<mdp::received_message> batch;
    while (!ctx.failed() && !example::interrupted() && (limit < 0 || result.echoed < limit)) {
        batch.clear();
        // Waits up to 100 ms for messages and appends up to 64 of them. Each owns its payload.
        ctx.receive(batch, 64, std::chrono::milliseconds(100));
        for (const mdp::received_message& m : batch) {
            // The message came from m.peer; the reply goes to the same peer. send() copies the payload, so the buffer is
            // free again when it returns, and the library resends the message until the peer has it.
            ctx.send(m.peer, m.payload.cspan());
            result.echoed++;
        }
    }
    // Give the last replies time to leave: stop() does not drain.
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    result.failed = ctx.failed();
    return result;
}

} // namespace echo
