// The records of the confirmed ids of receiver_window (a ring indexed by the id, ids beyond its span kept apart, lists of
// the entries by when they are due): sequences with computed answers for the order in which entries come out, ids beyond
// the ring, and a window filled to the span of its ring and past it.
#include "check.h"

#include "receiver_window.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <vector>

using namespace mdp;
using ms = std::chrono::milliseconds;

static time_point T(int64_t t)
{
    return time_point{} + ms(t);
}

namespace {

receiver_window::params params(size_t id_span, uint32_t doublings = 6)
{
    receiver_window::params p;
    p.repeat_delay = ms(100);
    p.max_backoff_doublings = doublings;
    p.id_span = id_span;
    return p;
}

// The ids of the entries a poll returns, in order; a repeated entry is negative.
std::vector<int64_t> due(receiver_window& w, int64_t t, size_t max_words = 100)
{
    std::vector<int64_t> out;
    for (const receiver_window::entry_out& e : w.poll(T(t), max_words)) {
        const auto id = static_cast<int64_t>(e.word & ((uint64_t{ 1 } << 56U) - 1));
        CHECK_EQ(e.word, wire::make_entry(wire::entry_received, static_cast<uint64_t>(id)));
        out.push_back(e.repeat ? -id : id);
    }
    return out;
}

using ids = std::vector<int64_t>;

// Entries come out by the time they are due, of equal times the smaller id first, whatever the order of the calls, and
// at most as many as asked for.
void order_of_entries()
{
    receiver_window w(params(64));
    w.accept(5, T(0));
    w.accept(3, T(0));
    w.accept(9, T(0));
    CHECK_EQ(w.unsent(), 3u);
    CHECK(due(w, 0, 2) == (ids{ 3, 5 }));
    CHECK_EQ(w.unsent(), 1u);
    CHECK(due(w, 0, 2) == (ids{ 9 }));
    CHECK_EQ(w.unsent(), 0u);
    CHECK(due(w, 199).empty()); // sent once: again after 2 * 100 ms
    CHECK(due(w, 200) == (ids{ -3, -5, -9 }));

    // A time that goes back, and a duplicate that arms an entry earlier than one armed before it.
    receiver_window back(params(64));
    back.accept(1, T(10));
    back.accept(2, T(5));
    back.accept(4, T(10));
    back.rearm(4, T(7));
    CHECK(due(back, 10) == (ids{ 2, 4, 1 }));
}

// Entries sent a different number of times wait in different lists: what comes out is in the order of their due times.
void across_the_lists()
{
    receiver_window w(params(64));
    w.accept(1, T(0));
    CHECK(due(w, 0) == (ids{ 1 })); // again at 200
    w.accept(2, T(100));
    CHECK(due(w, 100) == (ids{ 2 }));  // again at 300
    CHECK(due(w, 200) == (ids{ -1 })); // again at 200 + 400 = 600
    w.accept(3, T(250));
    CHECK(due(w, 600) == (ids{ 3, -2, -1 })); // due at 250, 300 and 600

    // A duplicate arms an entry at once; it counts the sends it had.
    receiver_window dup(params(64));
    dup.accept(1, T(0));
    CHECK(due(dup, 0) == (ids{ 1 }));
    dup.rearm(1, T(50));
    CHECK(due(dup, 50) == (ids{ -1 })); // sent twice: again at 50 + 400
    CHECK(due(dup, 449).empty());
    CHECK(due(dup, 450) == (ids{ -1 }));

    // The wait stops doubling.
    receiver_window capped(params(64, 1));
    capped.accept(1, T(0));
    CHECK(due(capped, 0) == (ids{ 1 }));
    for (const int64_t t : { 200, 400, 600 }) {
        CHECK(due(capped, t - 1).empty());
        CHECK(due(capped, t) == (ids{ -1 }));
    }
}

// The ends of the back-off: from a base of 1 ms the wait doubles 16 times and then stays; a base of 0 makes an entry due
// again at once, once a call, the smaller id first.
void ends_of_the_back_off()
{
    receiver_window::params p = params(64, 16);
    p.repeat_delay = ms(1);
    receiver_window longest(p);
    longest.accept(1, T(0));
    CHECK(due(longest, 0) == (ids{ 1 }));
    int64_t t = 0;
    for (uint32_t sends = 1; sends <= 18; sends++) {
        t += int64_t{ 1 } << std::min<uint32_t>(sends, 16);
        CHECK(due(longest, t - 1).empty());
        CHECK(due(longest, t) == (ids{ -1 }));
    }

    p.repeat_delay = ms(0);
    receiver_window none(p);
    none.accept(2, T(0));
    none.accept(1, T(0));
    CHECK(due(none, 0) == (ids{ 1, 2 }));
    CHECK(due(none, 0) == (ids{ -1, -2 }));
    CHECK(due(none, 0, 1) == (ids{ -1 }));
}

// The ring grows with the ids up to its span; ids beyond it are kept apart and answer the same.
void beyond_the_ring()
{
    receiver_window w(params(4096));
    w.accept(3000, T(0));
    w.accept(1, T(0));
    w.accept(100, T(0));
    CHECK_EQ(w.confirmed(), 3u);
    CHECK(due(w, 0) == (ids{ 1, 100, 3000 }));

    receiver_window small(params(64));
    small.accept(1, T(0));
    small.accept(1000, T(0));
    small.accept(70, T(0));
    CHECK(small.record_bytes() > receiver_window::ring_bytes(64));
    CHECK_EQ(small.confirmed(), 3u);
    CHECK_EQ(small.unsent(), 3u);
    CHECK(small.classify(1000) == receiver_window::verdict::duplicate);
    CHECK(due(small, 0) == (ids{ 1, 70, 1000 }));
    small.on_watermark(70);
    CHECK_EQ(small.pccmid(), 70u);
    CHECK_EQ(small.confirmed(), 1u);
    CHECK(small.classify(70) == receiver_window::verdict::stale);
    CHECK(small.classify(1000) == receiver_window::verdict::duplicate);
    CHECK(small.classify(71) == receiver_window::verdict::fresh);
    CHECK(due(small, 200) == (ids{ -1000 }));
    small.on_watermark(5000); // a long way past the ring
    CHECK(small.empty());
    small.accept(5001, T(300));
    CHECK(due(small, 300) == (ids{ 5001 }));

    small.accept(9000, T(300));
    small.reset();
    CHECK(small.empty());
    CHECK_EQ(small.pccmid(), 0u);
    CHECK_EQ(small.unsent(), 0u);
    CHECK(small.classify(1) == receiver_window::verdict::fresh);
    CHECK(due(small, 100'000).empty());
}

// The window at the limit of its span: every id from the watermark to the limit confirmed, and one past it.
void span_limit()
{
    receiver_window::params p;
    receiver_window win(p);
    const uint64_t span = p.id_span;
    CHECK_EQ(span, uint64_t{ 131072 }); // the default of max_enqueued_packets
    for (uint64_t id = 1; id <= span; id++) {
        win.accept(id, T(0));
    }
    win.accept(span + 1, T(0)); // beyond the ring
    CHECK_EQ(win.confirmed(), span + 1);
    CHECK(win.record_bytes() > receiver_window::ring_bytes(span));
    CHECK(win.record_bytes() <= (span + 1) * 2 * 64);
    std::printf("ring at the span limit %llu ids: %zu bytes\n", static_cast<unsigned long long>(span), win.record_bytes());
    for (const bool repeat : { false, true }) {
        const auto out = win.poll(T(repeat ? 1000 : 0), span + 1);
        CHECK_EQ(out.size(), span + 1);
        uint64_t wrong = 0;
        for (size_t i = 0; i < out.size(); i++) {
            wrong += out[i].word != wire::make_entry(wire::entry_received, i + 1) || out[i].repeat != repeat ? 1 : 0;
        }
        CHECK_EQ(wrong, uint64_t{ 0 });
    }
    win.on_watermark(span / 2);
    CHECK_EQ(win.confirmed(), span + 1 - (span / 2));
    win.on_watermark(span + 1);
    CHECK_EQ(win.confirmed(), uint64_t{ 0 });
    CHECK(win.empty());
}

} // namespace

int main()
{
    order_of_entries();
    across_the_lists();
    ends_of_the_back_off();
    beyond_the_ring();
    span_limit();
    return CHECK_RESULT();
}
