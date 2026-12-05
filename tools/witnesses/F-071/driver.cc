// F-071 witness driver: the record of one established peer, driven directly with a made-up clock (a round every
// millisecond). 256 messages of one datagram to a peer that never confirms, retransmission timeout 10 ms, retry limit
// 3. A round takes at most `room` datagrams of the peer, as a round of the sender thread does. Counted per message:
// the retransmissions the record handed out for sending before the message was given up (event timeout).
#include "mdp/context.h"
#include "peer.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <map>
#include <memory>
#include <mutex>
#include <vector>

using namespace std::chrono_literals;

// 32 datagrams a round for the first 8 rounds (all messages go out), then `later`.
static void run(const char* what, size_t later)
{
    constexpr int messages = 256;
    mdp::config cfg;
    cfg.packet_retransmission_timeout = 10ms;
    cfg.retransmission_retry_limit = 3;
    auto p = std::make_shared<mdp::mdp_peer>(0,
                                             mdp::resolve("127.0.0.1", "9"),
                                             cfg,
                                             std::make_shared<mdp::reassembly_budget>(1 << 20, 16),
                                             1,
                                             nullptr);
    {
        std::scoped_lock lock(p->mtx);
        std::vector<mdp::sender_window::event> ev;
        p->observe(5, p->my_inc, ev); // the peer has answered: data may go
    }
    for (int i = 0; i < messages; i++) {
        mdp::msg_id id = 0;
        p->enqueue(std::make_shared<const mdp::buffer>(100), 100000, 100000, id);
    }
    std::map<mdp::msg_id, int> again;
    std::map<int, int> at_timeout; // retransmissions handed out -> messages given up after so many
    auto now = std::chrono::steady_clock::now();
    int ended = 0;
    for (int round = 0; round < 100000 && ended < messages; round++, now += 1ms) {
        std::vector<mdp::mdp_peer::tx_item> items;
        std::vector<mdp::sender_window::event> ev;
        p->collect_tx(now, round < 8 ? 32 : later, 65536, items, ev);
        for (const auto& i : items) {
            again[i.id] += i.retransmission ? 1 : 0;
        }
        for (const auto& e : ev) {
            if (e.kind == mdp::sender_window::event_kind::timeout) {
                ended++;
                at_timeout[again[e.id]]++;
            }
        }
    }
    std::printf("%s: %d of %d messages given up (retry limit 3)\n", what, ended, messages);
    for (const auto& [n, count] : at_timeout) {
        std::printf("  after %d retransmissions handed out: %d\n", n, count);
    }
}

int main()
{
    run("32 datagrams a round throughout", 32);
    run("32 datagrams a round, 1 from round 8 on", 1);
}
