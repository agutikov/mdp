// The MDP use of the stream sink: take() hands out views of the received messages, the program reads each where the library
// put it, and release() gives them back. Messages arrive in the order received, not in that of their numbers.
#include "stream.h"

#include "payload.h"
#include "run.h"

#include "mdp/batch.h"
#include "mdp/context.h"

#include <chrono>
#include <stdexcept>
#include <vector>

namespace stream {

received sink(mdp::config cfg, uint64_t count, bool check, std::chrono::seconds idle)
{
    mdp::context ctx(cfg);
    ctx.start();
    // The receiver of the context: one, for all peers. Views are taken from it and released to it, in that order.
    auto receiver = ctx.open_receiver();
    if (!receiver) {
        throw std::runtime_error("the context is stopping");
    }
    example::announce("stream sink", ctx);

    std::vector<bool> seen(count, false); // allocated before the stream starts
    received result;
    while (result.messages < count) {
        // Up to 256 messages that arrived; waits up to `idle` for the first. Nothing is copied or allocated for them.
        const auto views = receiver->take(256, idle);
        if (views.empty()) {
            break; // the source is gone
        }
        for (const mdp::received_view& view : views) {
            // A message of one datagram is the one block `payload` names (a larger one has `blocks`: see filecopy).
            if (view.payload.size() < sizeof(uint64_t)) {
                result.wrong++;
                continue;
            }
            const uint64_t number = number_of(view.payload);
            if (number >= count || seen[number] || (check && !matches(view.payload, number))) {
                result.wrong++;
                continue;
            }
            seen[number] = true;
            result.messages++;
        }
        receiver->release(views.size()); // the views' bytes are the library's again
    }
    // The source learns the outcomes of the last messages: stop() sends the confirmations still owed.
    ctx.stop(std::chrono::seconds(5));
    return result;
}

} // namespace stream
