// The MDP use of the echo client: connect(), send() and receive().
//
// The library retransmits what is lost, but this client waits only 200 ms for an echo: when none came by then it sends the
// same body again as a new message (5 sends in all), so the server may see a body more than once.
#include "echo.h"

#include "mdp/context.h"

#include <algorithm>
#include <chrono>
#include <span>
#include <string>
#include <vector>

namespace echo {

int ask(mdp::config cfg, const mdp::endpoint& server, int count)
{
    mdp::context ctx(cfg);
    ctx.start();
    const mdp::peer_id peer = ctx.connect(server); // a name for the server in this context; nothing is sent yet

    int echoed = 0;
    for (int i = 0; i < count; i++) {
        const std::string body = "message " + std::to_string(i);
        const mdp::buffer payload(std::as_bytes(std::span<const char>(body)));

        bool ok = false;
        for (int attempt = 0; attempt < 5 && !ok; attempt++) {
            if (ctx.send(peer, payload.cspan()).status != mdp::send_status::ok) {
                break;
            }
            std::vector<mdp::received_message> in;
            ctx.receive(in, 16, std::chrono::milliseconds(200));
            for (const mdp::received_message& m : in) {
                ok = ok || std::ranges::equal(m.payload.cspan(), payload.cspan()); // anything else is an old duplicate
            }
        }
        if (!ok) {
            return echoed;
        }
        echoed++;
    }
    return echoed;
}

} // namespace echo
