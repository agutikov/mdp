// Property tests of the two windows over a simulated network: many seeded
// sequences of sends, losses, duplications, reordering, delays and stalls of
// the application, with a discrete clock. A failing sequence prints its seed
// (run `test_properties <seed>` to replay it alone).
//
// Invariants (checked while running and after quiescence):
//   1. each message reaches the application at most once; with unlimited
//      retries and a network that is not dead, exactly once
//   2. the watermark never exceeds (smallest unconfirmed id) - 1 and never decreases
//   3. in flight <= the window limit; confirmations kept by the receiver stay
//      within a bound computed from the window, the watermark period and the
//      network delay
//   4. after quiescence all state of both windows is empty
//   5. invariance: the set of delivered messages does not change when the
//      arrival order of a fixed packet set is shuffled, when every packet is
//      duplicated, or when the sequences run on 1 or on 4 threads
// and every run is held to the oracle (tests/oracle/oracle.h).
#include "check.h"

#include "oracle/oracle.h"
#include "receiver_window.h"
#include "sender_window.h"

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <deque>
#include <map>
#include <memory>
#include <random>
#include <set>
#include <string>
#include <thread>
#include <vector>

using namespace mdp;
using ms = std::chrono::milliseconds;

namespace {

struct scenario
{
    double loss = 0.1;
    double dup = 0.1;
    int max_delay = 5; // ticks (ms); reordering comes from the spread
    int send_permille = 500;
    int consume_permille = 500;
    uint32_t max_retries = 1000;
    uint32_t window = 32;
    size_t rx_queue = 16;
    int total = 300;
    bool stall = true; // the application stops taking messages for a while
    int rto = 10;
    int delay = 5;
    int wm_period = 10;
};

struct packet
{
    enum kind_t
    {
        data,
        watermark,
        confirmation,
    } kind;
    msg_id id = 0;
    uint64_t w = 0;
    std::vector<uint64_t> entries;
};

struct outcome
{
    std::set<oracle::reliable_channel::key> delivered;
    std::set<msg_id> timed_out;
    std::vector<std::string> problems;
    uint64_t ticks = 0;
    uint64_t retransmissions = 0, duplicates = 0, stale = 0, queue_full = 0, ignored = 0;
    size_t max_confirmed = 0;
};

time_point T(int64_t t)
{
    return time_point{} + ms(t);
}

std::shared_ptr<const buffer> payload_of(msg_id id)
{
    buffer b(oracle::pattern_size(id, 200));
    oracle::fill_pattern(id, b.span());
    return std::make_shared<const buffer>(std::move(b));
}

outcome run(uint64_t seed, const scenario& sc)
{
    std::mt19937_64 rng(seed);
    auto chance = [&](double p) { return std::uniform_real_distribution<double>(0, 1)(rng) < p; };
    auto uniform = [&](int lo, int hi) { return std::uniform_int_distribution<int>(lo, hi)(rng); };

    outcome out;
    oracle::reliable_channel orc;

    sender_window::params sparams;
    sparams.retransmission_timeout = ms(sc.rto);
    sparams.max_retries = sc.max_retries;
    sparams.delivery_timeout = ms(3000);
    sender_window S(sparams);
    receiver_window::params rparams;
    rparams.delay = ms(sc.delay);
    rparams.max_retries = 8;
    receiver_window R(rparams);

    std::multimap<int64_t, packet> net;
    std::deque<std::pair<msg_id, std::shared_ptr<const buffer>>> rxq;
    std::set<msg_id> unconfirmed; // sent; neither received-confirmed nor abandoned (sender's view)
    std::set<msg_id> app_taken;
    std::set<msg_id> delivered_events;
    msg_id next_id = 0;
    uint64_t last_w = 0;
    int64_t now = 0;
    const int64_t latency_max = sc.max_delay + 1;
    // confirmations kept by R: the window, plus what was sent between watermark announcements and while
    // they travel (one message per tick at most), plus slack
    const size_t bound = sc.window + static_cast<size_t>(sc.wm_period + 2 * latency_max + 2 * sc.delay + 2 * sc.rto) + 64;

    auto fail = [&](const std::string& s) {
        if (out.problems.size() < 5) {
            out.problems.push_back(s + " (tick " + std::to_string(now) + ")");
        }
    };
    auto send = [&](packet p) {
        if (chance(sc.loss)) {
            return;
        }
        net.emplace(now + 1 + uniform(0, sc.max_delay), p);
        if (chance(sc.dup)) {
            net.emplace(now + 1 + uniform(0, sc.max_delay), p);
        }
    };
    auto sender_events = [&](const sender_window::actions& a) {
        for (const auto& e : a.events) {
            switch (e.kind) {
                case sender_window::event_kind::received:
                    if (!unconfirmed.erase(e.id)) {
                        fail("received event for an id that was not unconfirmed: " + std::to_string(e.id));
                    }
                    break;
                case sender_window::event_kind::delivered:
                    if (!app_taken.count(e.id)) {
                        fail("delivered event before the application took " + std::to_string(e.id));
                    }
                    if (!delivered_events.insert(e.id).second) {
                        fail("delivered event twice");
                    }
                    break;
                case sender_window::event_kind::timeout:
                    unconfirmed.erase(e.id);
                    out.timed_out.insert(e.id);
                    orc.timed_out(0, e.id);
                    break;
                case sender_window::event_kind::delivery_timeout:
                    break;
            }
        }
        out.ignored += a.ignored_entries;
    };

    bool sending_done = false;
    int64_t stall_until = sc.stall ? uniform(50, 300) : 0;
    const int64_t limit = 400000;
    for (now = 0; now < limit; now++) {
        // network
        while (!net.empty() && net.begin()->first <= now) {
            packet p = std::move(net.begin()->second);
            net.erase(net.begin());
            switch (p.kind) {
                case packet::data: {
                    auto v = R.classify(p.id);
                    if (v == receiver_window::verdict::stale) {
                        out.stale++;
                    } else if (v == receiver_window::verdict::duplicate) {
                        out.duplicates++;
                        R.rearm(p.id, T(now));
                    } else if (rxq.size() >= sc.rx_queue) {
                        out.queue_full++; // dropped unconfirmed
                    } else {
                        rxq.push_back({ p.id, payload_of(p.id) });
                        R.accept(p.id, T(now));
                    }
                    break;
                }
                case packet::watermark:
                    R.on_watermark(p.w);
                    break;
                case packet::confirmation:
                    sender_events(S.on_entries(p.entries, T(now)));
                    break;
            }
        }
        // application
        if (now >= stall_until && !rxq.empty() && uniform(0, 999) < sc.consume_permille) {
            auto [id, pl] = rxq.front();
            rxq.pop_front();
            orc.received(0, id, pl->cspan());
            out.delivered.insert({ 0, id });
            if (!app_taken.insert(id).second) {
                fail("application took " + std::to_string(id) + " twice");
            }
            R.on_delivered(id, T(now));
            if (sc.stall && uniform(0, 999) < 2) {
                stall_until = now + uniform(10, 100);
            }
        }
        // sender
        if (!sending_done && S.last_sent() - S.watermark() < sc.window && uniform(0, 999) < sc.send_permille) {
            next_id++;
            auto pl = payload_of(next_id);
            orc.sent(0, next_id, pl->cspan());
            unconfirmed.insert(next_id);
            S.on_sent(next_id, pl, T(now));
            send({ packet::data, next_id, 0, {} });
            sending_done = next_id >= static_cast<msg_id>(sc.total);
        }
        auto a = S.poll(T(now));
        for (auto& t : a.retransmit) {
            out.retransmissions++;
            send({ packet::data, t.id, 0, {} });
        }
        sender_events(a);
        if (now % sc.wm_period == 0) {
            uint64_t w = S.watermark();
            if (w < last_w) {
                fail("watermark decreased");
            }
            last_w = w;
            if (unconfirmed.empty() ? w != next_id : w + 1 > *unconfirmed.begin()) {
                fail("watermark " + std::to_string(w) + " claims unconfirmed id " +
                     std::to_string(unconfirmed.empty() ? 0 : *unconfirmed.begin()));
            }
            send({ packet::watermark, 0, w, {} });
        }
        auto entries = R.poll(T(now), 127);
        if (!entries.empty()) {
            packet p{ packet::confirmation, 0, 0, {} };
            for (auto& e : entries) {
                p.entries.push_back(e.word);
            }
            send(std::move(p));
        }
        // invariants 3
        if (S.pending() > sc.window || S.last_sent() - S.watermark() > sc.window) {
            fail("in flight above the window");
        }
        out.max_confirmed = std::max(out.max_confirmed, R.confirmed());
        if (R.confirmed() > bound) {
            fail("receiver keeps " + std::to_string(R.confirmed()) + " confirmations, bound " + std::to_string(bound));
        }
        if (!out.problems.empty()) {
            break;
        }
        // quiescence
        if (sending_done && net.empty() && rxq.empty() && S.empty() && R.empty()) {
            break;
        }
    }
    out.ticks = now;
    if (out.problems.empty() && !(sending_done && S.empty() && R.empty() && rxq.empty())) {
        out.problems.push_back("did not quiesce: pending " + std::to_string(S.pending()) + " awaiting " +
                               std::to_string(S.awaiting_delivery()) + " confirmed " + std::to_string(R.confirmed()) +
                               " delivered-entries " + std::to_string(R.delivered()) + " queue " + std::to_string(rxq.size()));
    }
    if (S.anomalies() != 0) {
        out.problems.push_back("sender window anomalies");
    }
    for (auto& p : orc.verify(true)) {
        out.problems.push_back(p);
    }
    if (sc.max_retries >= 1000 && !out.timed_out.empty()) {
        out.problems.push_back("a message timed out although retries are unlimited");
    }
    if (out.problems.empty() && sc.max_retries >= 1000 && out.delivered.size() != static_cast<size_t>(sc.total)) {
        out.problems.push_back("not exactly once: delivered " + std::to_string(out.delivered.size()));
    }
    return out;
}

std::vector<scenario> scenarios()
{
    std::vector<scenario> v;
    scenario base;
    v.push_back(base);
    scenario lossless = base;
    lossless.loss = 0;
    lossless.dup = 0;
    lossless.max_delay = 0;
    v.push_back(lossless);
    scenario heavy = base;
    heavy.loss = 0.5;
    heavy.dup = 0.3;
    heavy.max_delay = 30;
    v.push_back(heavy);
    scenario reorder = base;
    reorder.loss = 0;
    reorder.dup = 0.5;
    reorder.max_delay = 60;
    v.push_back(reorder);
    scenario tiny = base;
    tiny.rx_queue = 1;
    tiny.window = 4;
    tiny.consume_permille = 100;
    v.push_back(tiny);
    scenario giveup = base; // retries run out: timeouts; outcome unknown, never wrong
    giveup.loss = 0.6;
    giveup.max_retries = 2;
    giveup.total = 200;
    v.push_back(giveup);
    return v;
}

// 5. invariance of the receiver window under shuffling and duplication of a fixed packet set
void receiver_invariance(uint64_t seed)
{
    std::mt19937_64 rng(seed);
    std::set<msg_id> ids;
    int n = 1 + static_cast<int>(rng() % 200);
    for (int i = 0; i < n; i++) {
        ids.insert(1 + rng() % 300);
    }
    std::vector<msg_id> packets(ids.begin(), ids.end());
    std::set<msg_id> reference;
    for (int variant = 0; variant < 6; variant++) {
        std::vector<msg_id> order = packets;
        if (variant >= 1) {
            std::shuffle(order.begin(), order.end(), rng);
        }
        if (variant >= 3) { // every packet twice
            std::vector<msg_id> twice = order;
            twice.insert(twice.end(), order.begin(), order.end());
            if (variant >= 4) {
                std::shuffle(twice.begin(), twice.end(), rng);
            }
            order = twice;
        }
        receiver_window::params p;
        receiver_window R(p);
        std::set<msg_id> fresh;
        for (msg_id id : order) {
            auto v = R.classify(id);
            if (v == receiver_window::verdict::fresh) {
                R.accept(id, T(0));
                if (!fresh.insert(id).second) {
                    CHECK(false);
                }
            } else {
                CHECK(v == receiver_window::verdict::duplicate);
                R.rearm(id, T(0));
            }
        }
        if (variant == 0) {
            reference = fresh;
        }
        if (fresh != reference || fresh != ids) {
            std::fprintf(stderr, "receiver invariance failed, seed %llu variant %d\n", (unsigned long long)seed, variant);
            CHECK(false);
        }
        CHECK_EQ(R.confirmed(), ids.size());
    }
}

struct job_result
{
    uint64_t seed;
    size_t scenario_index;
    outcome out;
};

std::vector<job_result> run_all(const std::vector<uint64_t>& seeds, const std::vector<scenario>& scs, unsigned threads)
{
    std::vector<job_result> results(seeds.size() * scs.size());
    std::atomic<size_t> next{ 0 };
    auto worker = [&] {
        for (size_t i = next++; i < results.size(); i = next++) {
            size_t si = i / scs.size(), ci = i % scs.size();
            results[i] = { seeds[si], ci, run(seeds[si], scs[ci]) };
        }
    };
    std::vector<std::thread> ts;
    for (unsigned t = 0; t < threads; t++) {
        ts.emplace_back(worker);
    }
    for (auto& t : ts) {
        t.join();
    }
    return results;
}

} // namespace

int main(int argc, char** argv)
{
    auto scs = scenarios();
    if (argc == 2) { // replay one seed
        uint64_t seed = std::strtoull(argv[1], nullptr, 10);
        for (size_t i = 0; i < scs.size(); i++) {
            auto o = run(seed, scs[i]);
            std::printf("seed %llu scenario %zu: %s ticks %llu\n",
                        (unsigned long long)seed,
                        i,
                        o.problems.empty() ? "ok" : o.problems[0].c_str(),
                        (unsigned long long)o.ticks);
            CHECK(o.problems.empty());
        }
        return CHECK_RESULT();
    }

    // A pinned set (stable across runs) and a fresh batch (printed, so that a
    // failure can be replayed).
    std::vector<uint64_t> seeds;
    for (uint64_t s = 1; s <= 20; s++) {
        seeds.push_back(s);
    }
    uint64_t fresh_base = static_cast<uint64_t>(std::random_device{}()) << 8;
    const char* extra = std::getenv("MDP_PROPERTY_SEEDS");
    size_t fresh_count = extra ? std::strtoull(extra, nullptr, 10) : 20;
    for (uint64_t s = 0; s < fresh_count; s++) {
        seeds.push_back(fresh_base + s);
    }
    std::printf("property seeds: pinned 1..20, fresh %llu..%llu\n",
                (unsigned long long)fresh_base,
                (unsigned long long)(fresh_base + fresh_count - 1));

    auto one = run_all(seeds, scs, 1);
    auto four = run_all(seeds, scs, 4);
    size_t total_retx = 0, total_dup = 0, total_stale = 0, total_full = 0;
    for (size_t i = 0; i < one.size(); i++) {
        const auto& r = one[i];
        if (!r.out.problems.empty()) {
            std::fprintf(stderr,
                         "FAILED seed %llu scenario %zu: %s\n",
                         (unsigned long long)r.seed,
                         r.scenario_index,
                         r.out.problems[0].c_str());
            CHECK(false);
        }
        // invariance: the number of threads changes nothing
        if (r.out.delivered != four[i].out.delivered || r.out.timed_out != four[i].out.timed_out) {
            std::fprintf(stderr,
                         "FAILED seed %llu scenario %zu: result depends on the thread count\n",
                         (unsigned long long)r.seed,
                         r.scenario_index);
            CHECK(false);
        }
        total_retx += r.out.retransmissions;
        total_dup += r.out.duplicates;
        total_stale += r.out.stale;
        total_full += r.out.queue_full;
    }
    for (uint64_t s : seeds) {
        receiver_invariance(s);
    }
    std::printf("%zu runs: retransmissions %zu, duplicates dropped %zu, stale %zu, rx queue full %zu\n",
                one.size(),
                total_retx,
                total_dup,
                total_stale,
                total_full);
    CHECK(total_retx > 0 && total_dup > 0 && total_full > 0);
    return CHECK_RESULT();
}
