// Reliable delivery under seeded loss, duplication and reordering: two contexts
// over loopback with packet filters. The reduced matrix runs in the gate; the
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
    for (auto& c : cases) {
        auto o = lossy::run(c);
        std::printf("%s%s\n", o.ok ? "" : "FAILED ", o.summary.c_str());
        std::fflush(stdout);
    }
    return CHECK_RESULT();
}
