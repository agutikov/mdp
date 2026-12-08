// The two forms of the sender window's records (src/mdp/pending_store.h) held to each other: seeded sequences of every
// call, and after each call the same actions, observer calls and answers. The scenarios reach what the ring does apart
// from the map: growing, ids beyond its span, gaps between ids, and, with a message sent more often than there are lists or
// a clock that goes back, a record that does not join its deadline list at the end.

#include "check.h"
#include "mdp/buffer.h"
#include "pending_store.h"
#include "sender_window.h"
#include "wire.h"

#include <cstdint>
#include <cstdio>
#include <memory>
#include <random>
#include <string>
#include <vector>

using namespace mdp;

namespace {

using map_window = basic_sender_window<pending_map>;
using ring_window = basic_sender_window<pending_ring>;
using ms = std::chrono::milliseconds;

time_point at_ms(int64_t t)
{
    return time_point{} + ms(t);
}

// What a window reports about recovery, as text.
struct log_observer : recovery_observer
{
    std::string text;
    void retransmission(std::chrono::steady_clock::duration waited) override { note('r', waited.count()); }
    void block_retries(uint32_t retries) override { note('b', retries); }
    void recovered(std::chrono::steady_clock::duration took) override { note('c', took.count()); }
    void unrecovered() override { note('u', 0); }
    void note(char what, int64_t value)
    {
        text += what;
        text += std::to_string(value);
        text += ' ';
    }
};

std::string text_of(const sender_window_types::actions& a)
{
    std::string s;
    for (const auto& t : a.retransmit) {
        s += "t" + std::to_string(t.id) + "/" + std::to_string(t.attempt) + "/" + std::to_string(t.block) +
             (t.multipart ? "m" : "") + "/" + std::to_string(t.payload->size()) + " ";
    }
    for (const auto& e : a.events) {
        s += "e" + std::to_string(static_cast<int>(e.kind)) + "/" + std::to_string(e.id) + "/" +
             std::to_string(e.queued_at.time_since_epoch().count()) + "/" +
             std::to_string(e.first_tx.time_since_epoch().count()) + "/" + std::to_string(e.size) + "/" +
             std::to_string(e.retries) + " ";
    }
    return s + "i" + std::to_string(a.ignored_entries);
}

struct scenario
{
    const char* name;
    size_t id_span;   // sender_window::params::id_span (the ring grows to it)
    uint64_t gap;     // now and then ids are skipped, up to this many
    uint32_t retries; // sender_window::params::max_retries
    uint32_t doublings;
    int64_t step_ms;   // the clock advances 0 to this per call
    int confirm_share; // of 10 chances for a confirmation or a refusal
    bool backwards;    // the time given to a call is now and then before the one of the call before
};

struct tally
{
    uint64_t calls = 0;
    uint64_t transmissions = 0;
    uint64_t events = 0;
    uint64_t most_pending = 0;
    uint64_t widest = 0; // newest id less the watermark
};

bool run(const scenario& sc, uint64_t seed, int calls, tally& t)
{
    std::mt19937_64 rng(seed);
    const auto below = [&](uint64_t n) { return n == 0 ? uint64_t{ 0 } : rng() % n; };

    sender_window_types::params p;
    p.retransmission_timeout = ms(20);
    p.max_retries = sc.retries;
    p.max_backoff_doublings = sc.doublings;
    p.block_size = 100;
    p.id_span = sc.id_span;
    map_window map(p);
    ring_window ring(p);
    log_observer map_log;
    log_observer ring_log;
    map.set_observer(&map_log);
    ring.set_observer(&ring_log);

    int64_t clock = 1000;
    uint64_t next_id = 1;
    std::vector<msg_id> sent;
    const auto some_id = [&]() -> msg_id {
        if (sent.empty() || below(10) == 0) {
            return below(next_id + 3);
        }
        const size_t back = below(4) == 0 ? below(sent.size()) : below(std::min<size_t>(sent.size(), 40));
        return sent[sent.size() - 1 - back];
    };

    for (int call = 0; call < calls; call++) {
        clock += static_cast<int64_t>(below(static_cast<uint64_t>(sc.step_ms) + 1));
        if (sc.backwards && below(4) == 0) {
            clock -= static_cast<int64_t>(below(static_cast<uint64_t>(sc.step_ms) * 3));
        }
        const time_point now = at_ms(clock);
        std::string a;
        std::string b;
        const uint64_t what = below(100);
        if (what < 40) {
            // A burst of sends at one time: one datagram mostly, some of several blocks.
            for (uint64_t n = 1 + below(12); n > 0; n--) {
                const size_t size = below(15) == 0 ? 101 + below(900) : 1 + below(100);
                const auto payload = std::make_shared<const buffer>(size);
                const time_point queued = at_ms(clock - static_cast<int64_t>(below(3)));
                const msg_id id = below(200) == 0 && next_id > 1 ? next_id - 1 : next_id++; // not increasing now and then
                map.on_sent(id, payload, now, queued);
                ring.on_sent(id, payload, now, queued);
                sent.push_back(id);
            }
            if (sc.gap != 0 && below(5) == 0) {
                next_id += 1 + below(sc.gap);
                map.skip(next_id - 1);
                ring.skip(next_id - 1);
            }
        } else if (what < 40 + static_cast<uint64_t>(sc.confirm_share) * 3) {
            std::vector<uint64_t> words;
            for (uint64_t n = 1 + below(8); n > 0; n--) {
                words.push_back(wire::make_entry(wire::entry_received, some_id()));
            }
            a = text_of(map.on_entries(words, now));
            b = text_of(ring.on_entries(words, now));
        } else if (what < 75) {
            a = text_of(map.poll(now));
            b = text_of(ring.poll(now));
        } else if (what < 85) {
            const size_t max = below(20);
            const size_t max_new = below(3) == 0 ? below(4) : 100;
            a = text_of(map.take(now, max, max_new));
            b = text_of(ring.take(now, max, max_new));
        } else if (what < 92) {
            const msg_id id = some_id();
            const uint32_t count = map.block_count(id);
            CHECK_EQ(count, ring.block_count(id));
            mdp::buffer bits(wire::window_bytes(count == 0 ? 8 : count));
            for (std::byte& x : bits.span()) {
                x = static_cast<std::byte>(below(3) == 0 ? 0xFFU : below(256));
            }
            a = text_of(map.on_block_entry(id, bits.cspan(), now));
            b = text_of(ring.on_block_entry(id, bits.cspan(), now));
        } else if (what < 95) {
            const std::vector<uint64_t> ids = { some_id(), some_id() };
            a = text_of(map.refuse(ids, now));
            b = text_of(ring.refuse(ids, now));
        } else if (what < 96 && below(10) == 0) {
            a = text_of(map.abandon_all(now));
            b = text_of(ring.abandon_all(now));
        }
        const msg_id id = some_id();
        const auto block = static_cast<uint32_t>(below(12));
        CHECK_EQ(map.block_wanted(id, block), ring.block_wanted(id, block));
        if (below(4) == 0) { // the datagram of an early retransmission is sent, or found confirmed meanwhile
            const sender_window_types::transmission early{ .id = id,
                                                           .payload = nullptr,
                                                           .block = block,
                                                           .multipart = below(2) == 0,
                                                           .early = true,
                                                           .previous = at_ms(clock - 1) };
            CHECK_EQ(map.take_early(early, now), ring.take_early(early, now));
        }
        CHECK_EQ(a, b);
        CHECK_EQ(map_log.text, ring_log.text);
        CHECK_EQ(map.watermark(), ring.watermark());
        CHECK_EQ(map.pending(), ring.pending());
        CHECK_EQ(map.empty(), ring.empty());
        CHECK_EQ(map.last_sent(), ring.last_sent());
        CHECK_EQ(map.anomalies(), ring.anomalies());
        CHECK(map.next_deadline() == ring.next_deadline());
        CHECK_EQ(map.blocks_waiting(), ring.blocks_waiting());
        if (call % 32 == 0) {
            CHECK_EQ(map.blocks_unsent(), ring.blocks_unsent()); // visits every pending message
        }
        if (check::failures() != 0) {
            std::printf("first difference: scenario \"%s\", seed %llu, call %d\n",
                        sc.name,
                        static_cast<unsigned long long>(seed),
                        call);
            return false;
        }
        map_log.text.clear();
        ring_log.text.clear();
        t.calls++;
        t.transmissions += static_cast<uint64_t>(std::count(a.begin(), a.end(), 't'));
        t.events += static_cast<uint64_t>(std::count(a.begin(), a.end(), 'e'));
        t.most_pending = std::max<uint64_t>(t.most_pending, map.pending());
        t.widest = std::max(t.widest, map.last_sent() - map.watermark());
    }
    return true;
}

} // namespace

int main()
{
    static const scenario scenarios[] = {
        { "default span, steady confirmations", 131072, 0, 5, 6, 3, 9, false },
        { "span of one ring, few confirmations", 64, 0, 3, 6, 2, 1, false },
        { "beyond the span, gaps between ids", 64, 500, 4, 2, 3, 3, false },
        { "growing ring, gaps", 4096, 30, 2, 1, 5, 4, false },
        { "many retransmissions", 1024, 0, 20, 16, 40, 1, false },
        { "sent more often than there are lists", 256, 0, 40, 1, 60, 0, false },
        { "clock that goes back", 1024, 0, 6, 2, 12, 3, true },
        { "no retries", 128, 3, 0, 0, 10, 2, false },
    };
    tally t;
    for (const scenario& sc : scenarios) {
        for (uint64_t seed = 1; seed <= 3; seed++) {
            if (!run(sc, seed, 900, t)) {
                return CHECK_RESULT();
            }
        }
    }
    // The scenarios must reach what they are for: more pending than one ring, ids far beyond a span of 64.
    CHECK(t.most_pending > 200);
    CHECK(t.widest > 5000);
    std::printf("sender window, map and ring: %llu calls, %llu transmissions, %llu events, at most %llu pending, "
                "widest span %llu, equal at every call\n",
                static_cast<unsigned long long>(t.calls),
                static_cast<unsigned long long>(t.transmissions),
                static_cast<unsigned long long>(t.events),
                static_cast<unsigned long long>(t.most_pending),
                static_cast<unsigned long long>(t.widest));
    return CHECK_RESULT();
}
