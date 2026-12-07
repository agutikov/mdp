// The ring and the lists of receiver_window against the reference (std::map and std::set, reference_receiver_window.h)
// fed the same seeded events: every verdict, every entry of every poll in its order, and the counts, equal at every step;
// then a window filled to the span of its ring and past it.
#include "check.h"
#include "reference_receiver_window.h"

#include "receiver_window.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <random>
#include <string>

using namespace mdp;
using ms = std::chrono::milliseconds;

static time_point T(int64_t t)
{
    return time_point{} + ms(t);
}

namespace {

struct scenario
{
    const char* name;
    int64_t delay_ms;
    uint32_t doublings;
    size_t id_span;
    uint64_t jump_percent; // a message id that is far ahead, in a hundred
    uint64_t back_percent; // a time that goes back by a few milliseconds, in a hundred
};

bool same(const std::vector<receiver_window::entry_out>& a, const std::vector<receiver_window::entry_out>& b)
{
    if (a.size() != b.size()) {
        return false;
    }
    for (size_t i = 0; i < a.size(); i++) {
        if (a[i].word != b[i].word || a[i].repeat != b[i].repeat) {
            return false;
        }
    }
    return true;
}

// One seeded run: returns the number of events fed (for the summary line).
uint64_t run(const scenario& sc, uint64_t seed, uint64_t events)
{
    std::mt19937_64 rng(seed);
    const auto below = [&](uint64_t n) { return n == 0 ? uint64_t{ 0 } : rng() % n; };
    receiver_window::params p;
    p.repeat_delay = ms(sc.delay_ms);
    p.max_backoff_doublings = sc.doublings;
    p.id_span = sc.id_span;
    receiver_window win(p);
    reference::receiver_window ref(p);
    int64_t clock = 1000;
    uint64_t next_id = 1; // the next new id the sender sends
    std::vector<msg_id> seen;
    uint64_t checked = 0;
    for (uint64_t e = 0; e < events; e++) {
        clock += static_cast<int64_t>(below(7));
        const int64_t t = clock - (below(100) < sc.back_percent ? static_cast<int64_t>(below(4)) : 0);
        const uint64_t what = below(100);
        if (what < 45) {
            // A data datagram: a new id near the front (reordered by a few), a far one, a duplicate or an old one.
            msg_id id = next_id;
            const uint64_t kind = below(100);
            if (kind < sc.jump_percent) {
                id = next_id + below(3 * sc.id_span);
                next_id = std::max(next_id, id + 1);
            } else if (kind < 70 || seen.empty()) {
                id = next_id + below(4);
                next_id = std::max(next_id, id + 1);
            } else {
                id = seen[below(seen.size())];
            }
            if (id == 0) {
                id = 1;
            }
            const auto v = win.classify(id);
            CHECK(v == ref.classify(id));
            if (v == receiver_window::verdict::fresh) {
                win.accept(id, T(t));
                ref.accept(id, T(t));
                seen.push_back(id);
            } else if (v == receiver_window::verdict::duplicate) {
                win.rearm(id, T(t));
                ref.rearm(id, T(t));
            }
        } else if (what < 85) {
            const size_t words = 1 + below(40);
            CHECK(same(win.poll(T(t), words), ref.poll(T(t), words)));
        } else if (what < 98) {
            // A watermark: the ids below some id, now and then a long way past the ring.
            const uint64_t w = what < 96 ? ref.pccmid() + below(30) : ref.pccmid() + below(4 * sc.id_span);
            win.on_watermark(w);
            ref.on_watermark(w);
            seen.erase(std::remove_if(seen.begin(), seen.end(), [&](msg_id id) { return id <= w; }), seen.end());
        } else if (what < 99 || below(8) == 0) {
            win.reset();
            ref.reset();
            seen.clear();
            next_id = 1 + below(3);
        }
        CHECK_EQ(win.confirmed(), ref.confirmed());
        CHECK_EQ(win.unsent(), ref.unsent());
        CHECK_EQ(win.pccmid(), ref.pccmid());
        CHECK_EQ(win.empty(), ref.confirmed() == 0);
        checked++;
        if (check::failures() != 0) {
            std::fprintf(stderr,
                         "scenario %s seed %llu event %llu\n",
                         sc.name,
                         static_cast<unsigned long long>(seed),
                         static_cast<unsigned long long>(e));
            return checked;
        }
    }
    // Everything still due comes out the same, until the window is empty.
    for (int round = 0; round < 40 && ref.confirmed() != 0; round++) {
        clock += 100'000;
        CHECK(same(win.poll(T(clock), 1000), ref.poll(T(clock), 1000)));
    }
    return checked;
}

void differential()
{
    static const scenario scenarios[] = {
        { "default back-off", 100, 6, 65536, 1, 10 },
        { "no doubling", 100, 0, 256, 2, 10 },
        { "no delay", 0, 3, 128, 2, 20 },
        { "longest back-off", 1, 16, 128, 3, 5 },
        { "small span, many far ids", 10, 6, 64, 30, 10 },
        { "one list of sends", 50, 1, 1024, 1, 0 },
    };
    uint64_t total = 0;
    for (const scenario& sc : scenarios) {
        for (uint64_t seed = 1; seed <= 20; seed++) {
            total += run(sc, seed, 4000);
            if (check::failures() != 0) {
                return;
            }
        }
    }
    std::printf("receiver window against the reference: %llu events in %zu scenarios, equal at every step\n",
                static_cast<unsigned long long>(total),
                std::size(scenarios));
}

// The window at the limit of its span (W-1): every id from the watermark to the limit confirmed, and one past it.
void span_limit()
{
    receiver_window::params p;
    receiver_window win(p);
    reference::receiver_window ref(p);
    const uint64_t span = p.id_span;
    CHECK_EQ(span, uint64_t{ 131072 }); // the default of max_enqueued_packets
    for (uint64_t id = 1; id <= span; id++) {
        win.accept(id, T(0));
        ref.accept(id, T(0));
    }
    win.accept(span + 1, T(0)); // beyond the ring
    ref.accept(span + 1, T(0));
    CHECK_EQ(win.confirmed(), span + 1);
    // 40 bytes a slot at the limit against two tree nodes of a map and a set (8 + 4 + 8 bytes and three pointers and a colour
    // each, 64 bytes a node as the allocator rounds them)
    std::printf("ring at the span limit %llu ids: %zu bytes (%zu a record), the node form about %llu bytes\n",
                static_cast<unsigned long long>(span),
                win.record_bytes(),
                sizeof(uint64_t) * 5,
                static_cast<unsigned long long>((span + 1) * 2 * 64));
    CHECK(win.record_bytes() <= (span + 1) * 2 * 64);
    CHECK(same(win.poll(T(0), span + 1), ref.poll(T(0), span + 1)));
    CHECK(same(win.poll(T(1000), span + 1), ref.poll(T(1000), span + 1)));
    win.on_watermark(span / 2);
    ref.on_watermark(span / 2);
    CHECK_EQ(win.confirmed(), ref.confirmed());
    win.on_watermark(span + 1);
    ref.on_watermark(span + 1);
    CHECK_EQ(win.confirmed(), uint64_t{ 0 });
    CHECK(win.empty());
}

} // namespace

int main()
{
    differential();
    span_limit();
    return CHECK_RESULT();
}
