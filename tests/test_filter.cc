// The seeded packet filter's corruption mode and the thread-placement keys.
#include "check.h"

#include "mdp/context.h"
#include "mdp/filter.h"

#include <array>
#include <sched.h>
#include <system_error>

using namespace std::chrono_literals;

static int first_allowed_cpu()
{
    cpu_set_t set;
    if (sched_getaffinity(0, sizeof(set), &set) != 0) {
        return -1;
    }
    for (int i = 0; i < CPU_SETSIZE; i++) {
        if (CPU_ISSET(i, &set)) {
            return i;
        }
    }
    return -1;
}

static void corruption()
{
    std::array<std::byte, 200> datagram{};
    mdp::endpoint ep = mdp::resolve("127.0.0.1", "9");
    mdp::loss_filter_config fc;
    fc.seed = 7;
    fc.tx_corrupt = 0.5;
    fc.corrupt_min_size = 100;

    auto run = [&](size_t size) {
        mdp::loss_filter f(fc);
        auto hook = f.hook();
        std::vector<int64_t> bits;
        for (int i = 0; i < 400; i++) {
            auto v = hook(mdp::filter_direction::tx, ep, std::span<const std::byte>(datagram).first(size));
            bits.push_back(v.corrupt_bit);
            CHECK(!v.drop);
            if (v.corrupt_bit >= 0) {
                // Only the payload part (after the 20-byte header) is changed, inside the datagram.
                CHECK(v.corrupt_bit >= 8 * (int64_t)mdp::datagram_header_size);
                CHECK(v.corrupt_bit < 8 * (int64_t)size);
            }
        }
        return std::make_pair(bits, f.tx_counts());
    };
    auto a = run(200);
    auto b = run(200);
    CHECK(a.first == b.first); // the same seed gives the same verdicts
    CHECK(a.second.corrupted > 100 && a.second.corrupted < 300);
    CHECK_EQ(a.second.seen, 400u);
    auto small = run(99); // below corrupt_min_size
    CHECK_EQ(small.second.corrupted, 0u);
    fc.tx_corrupt = 0;
    CHECK_EQ(run(200).second.corrupted, 0u);
}

static void placement()
{
    auto cfg = mdp::config::from_string("engine_cpu=3");
    CHECK_EQ(cfg.engine_cpu, 3);
    CHECK(cfg.to_string().find("engine_cpu=3\n") != std::string::npos);
    CHECK_EQ(mdp::config::from_string("engine_cpu=any").engine_cpu, -1);
    CHECK(mdp::config().to_string().find("engine_cpu=any\n") != std::string::npos);
    bool threw = false;
    try {
        mdp::config::from_string("engine_cpu=first");
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    CHECK(threw);

    int cpu = first_allowed_cpu();
    CHECK(cpu >= 0);
    mdp::config ok = mdp::config::from_string("log_level=off");
    ok.listen = mdp::resolve("127.0.0.1", "0");
    ok.engine_cpu = cpu;
    {
        mdp::context c(ok);
        c.start();
        c.stop();
    }
    mdp::config bad = mdp::config::from_string("log_level=off");
    bad.listen = mdp::resolve("127.0.0.1", "0");
    bad.engine_cpu = 60000; // no such CPU
    threw = false;
    try {
        mdp::context c(bad);
        c.start();
    } catch (const std::system_error&) {
        threw = true;
    }
    CHECK(threw);
}

int main()
{
    corruption();
    placement();
    return CHECK_RESULT();
}
