// Every option of the data path (docs/options.md) at each setting gives the same answer: the messages of the lossy harness,
// of one datagram and of several, under loss, duplication and reordering, held to the oracle; then all of them together.
// What the one option that changes the statistics leaves out is checked beside, and which datagrams start the pause of
// receiving.

#include "lossy_harness.h"
#include "receiver.h"

#include <string>
#include <vector>

namespace {

struct setting
{
    const char* name;
    const char* keys; // "key=value" lines of both contexts
};

const setting settings[] = {
    { "defaults", "" },
    { "send_wait no_gather", "send_wait=no_gather" },
    { "send_wait after short wait", "send_wait=gather_after_short_wait\nsend_wait_interval=50us" },
    { "send_wait after round", "send_wait=gather_after_round" },
    { "send_wait fixed sleep", "send_wait=fixed_sleep\nsend_wait_pause=20us" },
    { "send_wait_pause 2ms", "send_wait_pause=2ms\nsend_wait_min_datagrams=1\nsend_wait_interval=1s" },
    { "no peer counters", "peer_traffic_counters=false" },
    { "receive_clock datagram", "receive_clock=datagram" },
    { "receive_gather_pause", "receive_gather_pause=200us" },
    { "no receive_gather_pause", "receive_gather_pause=0s" },
    { "confirmation repeats late", "confirmation_repeat_delay=300ms" },
    { "all together",
      "send_wait=gather_after_round\npeer_traffic_counters=false\n"
      "receive_clock=datagram\nreceive_gather_pause=200us\nconfirmation_repeat_delay=300ms" },
    { "all together, no offloads",
      "send_wait=gather_after_round\npeer_traffic_counters=false\n"
      "receive_clock=datagram\nreceive_gather_pause=200us\nconfirmation_repeat_delay=300ms\n"
      "send_segmentation=false\nreceive_coalescing=false" },
};

void answers()
{
    uint64_t seed = 1;
    for (const setting& s : settings) {
        for (const bool large : { false, true }) {
            lossy::test_case c;
            c.name = std::string(s.name) + (large ? ", blocks" : "");
            c.loss = 0.05;
            c.duplicate = 0.05;
            c.reorder = 0.10;
            c.messages = large ? 120 : 800;
            c.max_size = large ? 20000 : 1000;
            c.sender_threads = 2;
            c.consumer_threads = 2;
            c.seed = seed++;
            c.config = s.keys;
            const auto o = lossy::run(c);
            std::printf("%s%s\n", o.ok ? "" : "FAILED ", o.summary.c_str());
            std::fflush(stdout);
        }
    }
}

// peer_traffic_counters=false: the peer's counters of datagrams stay 0, the instance's are kept, and so is the count of
// confirmed messages of both.
void peer_counters()
{
    using namespace std::chrono_literals;
    for (const bool per_peer : { true, false }) {
        mdp::config cfg = mdp::config::from_string("log_level=warn");
        cfg.peer_traffic_counters = per_peer;
        cfg.listen = mdp::resolve("127.0.0.1", "0");
        mdp::context a(cfg);
        mdp::context b(cfg);
        a.start();
        b.start();
        const auto peer = a.connect(b.local_endpoint());
        const mdp::buffer payload(100);
        for (int i = 0; i < 50; i++) {
            CHECK(a.send(peer, payload.cspan()).status == mdp::send_status::ok);
        }
        CHECK(lossy::wait_for([&] { return a.stats_snapshot().counters.messages_confirmed == 50; }, 10s));
        const auto sa = a.stats_snapshot();
        const auto sb = b.stats_snapshot();
        CHECK(sa.counters.tx_data_packets >= 50);
        CHECK(sa.counters.messages_sent >= 50);
        CHECK(sb.counters.rx_data_packets >= 50);
        CHECK_EQ(sa.peers.at(0).counters.messages_confirmed, 50u);
        CHECK_EQ(sa.peers.at(0).counters.tx_data_packets, per_peer ? sa.counters.tx_data_packets : 0u);
        CHECK_EQ(sa.peers.at(0).counters.tx_decided_packets, per_peer ? sa.counters.tx_decided_packets : 0u);
        CHECK_EQ(sb.peers.at(0).counters.rx_data_packets, per_peer ? sb.counters.rx_data_packets : 0u);
        a.stop();
        b.stop();
    }
}

// Which data datagrams start a pause of receiving (receive_gather_pause): at least 32, 2048 bytes or less in the mean,
// faster than one per 10 us. A datagram is its block and a header.
void what_starts_a_pause()
{
    using namespace std::chrono_literals;
    constexpr auto gathers = mdp::receiver_state::gathers;
    CHECK(gathers(32, 32 * 1056, 100us));    // of 1K blocks, fast
    CHECK(gathers(62, 62 * 1056, 100us));    // what one segmented send brings
    CHECK(gathers(32, 32 * 2048, 319us));    // at the size and just under the rate
    CHECK(!gathers(31, 31 * 1056, 1us));     // few: little in flight
    CHECK(!gathers(1, 1056, 1us));           // a request that is alone in flight
    CHECK(!gathers(0, 0, 1us));              // confirmations only
    CHECK(!gathers(32, 32 * 1056, 320us));   // not faster than one per 10 us
    CHECK(!gathers(32, 32 * 2048 + 1, 5us)); // longer in the mean
    CHECK(!gathers(62, 62 * 4128, 100us));   // full 4K blocks
    CHECK(!gathers(35, 35 * 8224, 100us));   // full 8K blocks
}

} // namespace

int main()
{
    what_starts_a_pause();
    peer_counters();
    answers();
    return CHECK_RESULT();
}
