// The records of the sender window (pending_ring, src/mdp/pending_store.h): after every call of seeded sequences the
// store answers what a look at every record gives. The sequences reach what the ring does beside its slots: growing, ids
// beyond its span, gaps between ids, and, with a message sent more often than there are deadline lists or a clock that
// goes back, a record that does not join its list at the end.

#include "check.h"
#include "pending_store.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <map>
#include <random>
#include <utility>

using namespace mdp;

namespace {

using ms = std::chrono::milliseconds;

time_point at_ms(int64_t t)
{
    return time_point{} + ms(t);
}

struct kept
{
    time_point deadline;
    uint32_t attempts = 0;
    bool armed = false; // in the order of the deadlines
};

struct scenario
{
    const char* name;
    size_t id_span;   // the ring grows to it
    uint64_t gap;     // now and then ids are skipped, up to this many
    uint32_t retries; // a message sent more often is erased
    int64_t step_ms;  // the clock advances 0 to this per call
    int erase_share;  // of 10 chances for an erase of a confirmed message
    bool backwards;   // the time of a call is now and then before the one of the call before
};

struct tally
{
    uint64_t calls = 0;
    uint64_t most = 0;
    uint64_t widest = 0; // newest id less the oldest
    uint32_t attempts = 0;
};

sender_due first_of(const std::map<msg_id, kept>& all)
{
    sender_due first;
    for (const auto& [id, k] : all) {
        const std::pair due{ k.deadline, id };
        if (k.armed && (!first || due < *first)) {
            first = due;
        }
    }
    return first;
}

bool run(const scenario& sc, uint64_t seed, int calls, tally& t)
{
    std::mt19937_64 rng(seed);
    const auto below = [&](uint64_t n) { return n == 0 ? uint64_t{ 0 } : rng() % n; };

    pending_ring ring(sc.id_span, window_memory{});
    std::map<msg_id, kept> all;
    int64_t clock = 1000;
    msg_id next_id = 1;
    const auto some_id = [&]() -> msg_id { // mostly one that is kept
        if (all.empty() || below(10) == 0) {
            return 1 + below(next_id + 3);
        }
        const auto it = all.lower_bound(all.begin()->first + below(next_id - all.begin()->first));
        return it == all.end() ? all.rbegin()->first : it->first;
    };
    const auto remove = [&](msg_id id) {
        if (ring.find(id) != nullptr) {
            ring.disarm(id);
        }
        ring.erase(id); // nothing for an id that is not kept
        all.erase(id);
    };

    for (int call = 0; call < calls; call++) {
        clock += static_cast<int64_t>(below(static_cast<uint64_t>(sc.step_ms) + 1));
        if (sc.backwards && below(4) == 0) {
            clock -= static_cast<int64_t>(below(static_cast<uint64_t>(sc.step_ms) * 3));
        }
        const uint64_t what = below(100);
        if (what < 40) {
            // A burst of sends at one time; now and then a message of blocks, which has no deadline of its own.
            for (uint64_t n = 1 + below(12); n > 0; n--) {
                const msg_id id = next_id++;
                kept k{ .deadline = at_ms(clock + 20), .attempts = 0, .armed = below(15) != 0 };
                sender_entry e;
                e.deadline = k.deadline;
                ring.add(id, std::move(e));
                if (k.armed) {
                    ring.arm(id, *ring.find(id));
                }
                all.emplace(id, k);
            }
            if (sc.gap != 0 && below(5) == 0) {
                next_id += 1 + below(sc.gap);
            }
        } else if (what < 40 + (static_cast<uint64_t>(sc.erase_share) * 3)) {
            for (uint64_t n = 1 + below(8); n > 0; n--) {
                remove(some_id());
            }
        } else if (what < 95) {
            // What is due is sent again, with a doubled wait, or given up.
            for (sender_due due = ring.earliest(); due && due->first <= at_ms(clock); due = ring.earliest()) {
                const msg_id id = due->second;
                sender_entry& e = *ring.find(id);
                ring.disarm(id);
                if (e.attempts >= sc.retries) {
                    remove(id);
                    continue;
                }
                e.attempts++;
                e.deadline = at_ms(clock + (int64_t{ 20 } << std::min<uint32_t>(e.attempts, 2)));
                ring.arm(id, e);
                all[id] = { .deadline = e.deadline, .attempts = e.attempts, .armed = true };
                t.attempts = std::max(t.attempts, e.attempts);
            }
        } else if (below(20) == 0) {
            ring.clear();
            all.clear();
        }

        CHECK_EQ(ring.size(), all.size());
        if (!all.empty()) {
            CHECK_EQ(ring.oldest(), all.begin()->first);
        }
        CHECK(ring.earliest() == first_of(all));
        const msg_id probe = some_id();
        CHECK_EQ(ring.find(probe) != nullptr, all.contains(probe));
        if (call % 32 == 0) { // every record, oldest first
            auto expected = all.cbegin();
            std::as_const(ring).for_each([&](msg_id id, const sender_entry& e) {
                CHECK(expected != all.cend());
                if (expected != all.cend()) {
                    CHECK_EQ(id, expected->first);
                    CHECK(e.deadline == expected->second.deadline);
                    CHECK_EQ(e.attempts, expected->second.attempts);
                    ++expected;
                }
            });
            CHECK(expected == all.cend());
        }
        if (check::failures() != 0) {
            std::printf("first difference: scenario \"%s\", seed %llu, call %d\n",
                        sc.name,
                        static_cast<unsigned long long>(seed),
                        call);
            return false;
        }
        t.calls++;
        t.most = std::max<uint64_t>(t.most, all.size());
        if (!all.empty()) {
            t.widest = std::max<uint64_t>(t.widest, all.rbegin()->first - all.begin()->first);
        }
    }
    return true;
}

} // namespace

int main()
{
    static const scenario scenarios[] = {
        { "default span, steady confirmations", 131072, 0, 5, 3, 9, false },
        { "span of one ring, few confirmations", 64, 0, 3, 2, 1, false },
        { "beyond the span, gaps between ids", 64, 500, 4, 3, 3, false },
        { "growing ring, gaps", 4096, 30, 2, 5, 4, false },
        { "many retransmissions", 1024, 0, 20, 40, 1, false },
        { "sent more often than there are lists", 256, 0, 40, 60, 0, false },
        { "clock that goes back", 1024, 0, 6, 12, 3, true },
        { "no retries", 128, 3, 0, 10, 2, false },
    };
    tally t;
    for (const scenario& sc : scenarios) {
        for (uint64_t seed = 1; seed <= 3; seed++) {
            if (!run(sc, seed, 900, t)) {
                return CHECK_RESULT();
            }
        }
    }
    // The sequences must reach what they are for: more kept than one ring, ids far beyond a span of 64, and a message
    // sent more often than there are lists.
    CHECK(t.most > 200);
    CHECK(t.widest > 5000);
    CHECK(t.attempts > 20);
    std::printf("sender window's records: %llu calls, at most %llu kept, widest span %llu, sent %u times at most\n",
                static_cast<unsigned long long>(t.calls),
                static_cast<unsigned long long>(t.most),
                static_cast<unsigned long long>(t.widest),
                t.attempts + 1);
    return CHECK_RESULT();
}
