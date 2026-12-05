// F-062 witness driver: B knows an unpinned, idle peer (A connected, then stopped) and queues the largest message for
// it about when the peer has been silent for peer_heartbeat_timeout. A message that send() accepts ends in an event
// (here a timeout: A is gone). The copy of the payload inside send() lies between the lookup of the peer and the
// insertion into its queue; the eviction check runs every 100 ms, so the moment of the send is swept across it.
#include "mdp/context.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <span>
#include <thread>
#include <vector>

using namespace std::chrono_literals;

static mdp::config base()
{
    mdp::config c = mdp::config::from_string("listen=127.0.0.1:0\nblock_size=8192\npeer_heartbeat_delay=20ms\n"
                                             "peer_heartbeat_timeout=1s\npacket_retransmission_timeout=50ms\n"
                                             "retransmission_retry_limit=2");
    c.log.level = spdlog::level::off;
    return c;
}

// True when send() accepted the message and nothing ever happened to it: no event, no peer, state unknown.
static bool attempt(const std::vector<std::byte>& payload, std::chrono::milliseconds lead)
{
    mdp::context b(base());
    b.start();
    auto a = std::make_unique<mdp::context>(base());
    a->start();
    a->connect(b.local_endpoint());
    std::vector<mdp::peer_info> peers;
    for (int i = 0; i < 200 && peers.empty(); i++) {
        std::this_thread::sleep_for(10ms);
        peers = b.peers(mdp::peer_selection::all);
    }
    if (peers.size() != 1) {
        std::printf("setup failed: B has no peer\n");
        std::exit(2);
    }
    const mdp::peer_id id = peers[0].id;
    std::this_thread::sleep_for(200ms);
    a->stop();
    a.reset();
    std::this_thread::sleep_for(1000ms - lead);
    const auto sent = b.send(id, payload);
    if (sent.status != mdp::send_status::ok) {
        return false; // evicted before send() looked the peer up: refused, which is right
    }
    std::vector<mdp::event> events;
    for (int i = 0; i < 100 && events.empty(); i++) {
        b.poll_events(events, 1, 50ms);
    }
    return events.empty() && !b.peer(id).has_value() && b.message_state(id, sent.id) == mdp::message_status::unknown;
}

int main()
{
    const std::vector<std::byte> payload(mdp::max_message_size_for(8192));
    for (int n = 0; n < 60; n++) {
        if (attempt(payload, std::chrono::milliseconds(40 - 11 * (n % 16)))) {
            std::printf("send(): ok; 5 s later: no event, the peer gone, message_state unknown\n");
            return 1;
        }
    }
    std::printf("no accepted message was lost in 60 attempts\n");
    return 0;
}
