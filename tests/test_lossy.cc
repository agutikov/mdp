// Reliable delivery under seeded loss, duplication and reordering: two contexts
// over loopback with packet filters. The reduced matrix runs by default; the
// full matrix (100k messages per case) is test_lossy_heavy (suite `heavy`).
#include "lossy_harness.h"

#include <cmath>
#include <cstdlib>
#include <cstring>

int main(int argc, char** argv)
{
    bool heavy = argc > 1 && std::strcmp(argv[1], "--heavy") == 0;
    int n = heavy ? 100000 : 1000;
    std::vector<lossy::test_case> cases;
    auto add = [&](const char* name, double loss, double dup, double reorder) {
        lossy::test_case c;
        c.name = name;
        c.loss = loss;
        c.duplicate = dup;
        c.reorder = reorder;
        c.messages = n;
        c.seed = cases.size() + 1;
        cases.push_back(c);
    };
    add("loss 0%", 0, 0, 0);
    add("loss 1%", 0.01, 0, 0);
    add("loss 10%", 0.10, 0, 0);
    add("loss 30%", 0.30, 0, 0);
    add("loss 50%", 0.50, 0, 0);
    add("duplication 10%", 0, 0.10, 0);
    add("reordering 30%", 0, 0, 0.30);
    add("loss 10% dup 10% reorder 20%", 0.10, 0.10, 0.20);
    {
        lossy::test_case c;
        c.name = "slow application, rx queue 16";
        c.messages = n;
        c.rx_queue = 16;
        c.consumer_delay_us = heavy ? 0 : 200;
        c.loss = 0.05;
        c.seed = 99;
        cases.push_back(c);
    }
    {
        lossy::test_case c;
        c.name = "4 senders, 3 consumers";
        c.messages = n;
        c.sender_threads = 4;
        c.consumer_threads = 3;
        c.loss = 0.10;
        c.duplicate = 0.10;
        c.seed = 100;
        cases.push_back(c);
    }
    // The rules that pace and repair a stream, off and at settings that make each of them act all the time.
    auto with = [&](const char* name, const char* keys, double loss, double dup, double reorder, size_t max_size) {
        add(name, loss, dup, reorder);
        cases.back().config = keys;
        cases.back().max_size = max_size;
        cases.back().messages = max_size > 1024 ? n / 10 : n;
    };
    const char* off = "max_datagrams_in_flight=0\nwatermark_announce_ids=0\nearly_retransmission_distance=0\n"
                      "confirmation_hold_percent=0\nblocks_per_progress_report=0\n";
    const char* tight = "max_datagrams_in_flight=4\nwatermark_announce_ids=2\nearly_retransmission_distance=1\n"
                        "blocks_per_progress_report=2\n";
    // Four datagrams in flight move a few thousand datagrams a second under these faults: the heavy tier takes a tenth of
    // the messages for the tight cases.
    const int tight_less = heavy ? 10 : 1;
    with("rules off, loss 10% dup 10% reorder 20%", off, 0.10, 0.10, 0.20, 1024);
    with("rules tight, loss 10% dup 10% reorder 20%", tight, 0.10, 0.10, 0.20, 1024);
    cases.back().messages /= tight_less;
    with("rules off, large messages, loss 5% reorder 20%", off, 0.05, 0, 0.20, 100000);
    with("large messages, loss 5% reorder 20%", "", 0.05, 0, 0.20, 100000);
    with("rules tight, large messages, loss 5% dup 5% reorder 20%", tight, 0.05, 0.05, 0.20, 100000);
    cases.back().messages /= tight_less;
    {
        lossy::test_case c;
        c.name = "slow application, confirmations held, loss 5% reorder 20%";
        c.messages = n;
        c.rx_queue = 64;
        c.config = "max_datagrams_in_flight=16\n";
        c.consumer_delay_us = heavy ? 0 : 200;
        c.loss = 0.05;
        c.reorder = 0.20;
        c.seed = 101;
        cases.push_back(c);
    }
    for (auto& c : cases) {
        auto o = lossy::run(c);
        std::printf("%s%s\n", o.ok ? "" : "FAILED ", o.summary.c_str());
        std::fflush(stdout);
    }
    return CHECK_RESULT();
}
