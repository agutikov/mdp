// sender_window and receiver_window driven by scripted events: the worked
// sequences of the reliability design, with their computed states.
#include "check.h"

#include "receiver_window.h"
#include "sender_window.h"

#include <array>
#include <cstdint>

using namespace mdp;
using ms = std::chrono::milliseconds;
using ev = sender_window::event_kind;

static time_point T(int64_t t)
{
    return time_point{} + ms(t);
}

static sender_window::payload_ptr pl(uint8_t b = 1)
{
    mdp::buffer x(1);
    x.data()[0] = std::byte{ b };
    return std::make_shared<const mdp::buffer>(std::move(x));
}

static sender_window::params sp(uint32_t retries = 3)
{
    sender_window::params p;
    p.retransmission_timeout = ms(200);
    p.max_retries = retries;
    return p;
}

static receiver_window::params rp()
{
    receiver_window::params p;
    p.delay = ms(100);
    p.repeat_delay = ms(100);
    return p;
}

static uint64_t R(uint64_t id)
{
    return wire::make_entry(wire::entry_received, id);
}

static bool has(const sender_window::actions& a, ev kind, msg_id id)
{
    for (auto& e : a.events) {
        if (e.kind == kind && e.id == id) {
            return true;
        }
    }
    return false;
}

static std::vector<uint64_t> words(const std::vector<receiver_window::entry_out>& v)
{
    std::vector<uint64_t> w;
    for (auto& e : v) {
        w.push_back(e.word);
    }
    return w;
}

// 1. one lost data packet
static void lost_data()
{
    sender_window s(sp());
    receiver_window r(rp());
    for (msg_id id = 1; id <= 3; id++) {
        s.on_sent(id, pl(), T(0));
    }
    CHECK_EQ(s.watermark(), 0u);
    CHECK_EQ(s.pending(), 3u);

    // 2 is lost; R gets 1 and 3
    CHECK(r.classify(1) == receiver_window::verdict::fresh);
    r.accept(1, T(1));
    r.accept(3, T(1));
    auto out = r.poll(T(1), 100);
    CHECK((words(out) == std::vector<uint64_t>{ R(1), R(3) }));
    CHECK(!out[0].repeat);

    std::array<uint64_t, 2> e13 = { R(1), R(3) };
    auto a = s.on_entries(e13, T(2));
    CHECK(has(a, ev::delivered, 1) && has(a, ev::delivered, 3));
    CHECK_EQ(s.pending(), 1u);
    CHECK_EQ(s.watermark(), 1u); // not 3 (the wrong answer of the original)

    r.on_watermark(1);
    CHECK_EQ(r.confirmed(), 1u);
    CHECK(r.classify(1) == receiver_window::verdict::stale);
    CHECK(r.classify(3) == receiver_window::verdict::duplicate);

    CHECK(s.poll(T(199)).retransmit.empty());
    a = s.poll(T(200));
    CHECK_EQ(a.retransmit.size(), 1u);
    CHECK_EQ(a.retransmit[0].id, 2u);
    CHECK_EQ(a.retransmit[0].attempt, 1u);
    CHECK(s.next_deadline() == T(600));

    CHECK(r.classify(2) == receiver_window::verdict::fresh); // 2 > 1, not confirmed
    r.accept(2, T(201));
    out = r.poll(T(201), 100);
    CHECK((words(out) == std::vector<uint64_t>{ R(2), R(3) })); // 3 repeats (1 + 2d)
    CHECK(!out[0].repeat && out[1].repeat);

    std::array<uint64_t, 2> e23 = { R(2), R(3) };
    a = s.on_entries(e23, T(202));
    CHECK(has(a, ev::delivered, 2));
    CHECK_EQ(a.ignored_entries, 1u); // 3 was already confirmed
    CHECK_EQ(s.pending(), 0u);
    CHECK_EQ(s.watermark(), 3u);

    r.on_watermark(3);
    CHECK_EQ(r.confirmed(), 0u);
    CHECK_EQ(r.pccmid(), 3u);
    CHECK_EQ(r.unsent(), 0u);
}

// 2. one lost confirmation
static void lost_confirmation()
{
    sender_window s(sp());
    receiver_window r(rp());
    s.on_sent(1, pl(), T(0));
    r.accept(1, T(1));
    auto out = r.poll(T(1), 10); // entry lost
    CHECK_EQ(out.size(), 1u);

    CHECK_EQ(s.poll(T(200)).retransmit.size(), 1u);
    CHECK(r.classify(1) == receiver_window::verdict::duplicate);
    r.rearm(1, T(201));
    out = r.poll(T(201), 10);
    CHECK((words(out) == std::vector<uint64_t>{ R(1) })); // one entry, not two
    CHECK(out[0].repeat);

    std::array<uint64_t, 1> e = { R(1) };
    auto a = s.on_entries(e, T(202));
    CHECK(has(a, ev::delivered, 1));
    CHECK_EQ(s.watermark(), 1u);
    r.on_watermark(1);
    CHECK(r.empty());
}

// 3. duplicate data and a stale copy
static void duplicate_data()
{
    receiver_window r(rp());
    r.on_watermark(4);
    CHECK(r.classify(5) == receiver_window::verdict::fresh);
    r.accept(5, T(0));
    CHECK(r.classify(5) == receiver_window::verdict::duplicate);
    r.poll(T(0), 10);
    r.rearm(5, T(1));
    auto out = r.poll(T(1), 10);
    CHECK_EQ(out.size(), 1u);
    CHECK_EQ(r.confirmed(), 1u);
    r.on_watermark(5);
    CHECK(r.classify(5) == receiver_window::verdict::stale);
    CHECK(r.classify(4) == receiver_window::verdict::stale);

    sender_window s(sp());
    s.on_sent(5, pl(), T(0));
    std::array<uint64_t, 2> twice = { R(5), R(5) };
    auto a = s.on_entries(twice, T(2));
    CHECK_EQ(a.events.size(), 1u);
    CHECK_EQ(a.ignored_entries, 1u);
}

// 4. reordered confirmations; reordered watermarks
static void reordered()
{
    sender_window s(sp());
    for (msg_id id = 1; id <= 3; id++) {
        s.on_sent(id, pl(), T(0));
    }
    CHECK_EQ(s.watermark(), 0u);
    std::array<uint64_t, 1> c = { R(3) }, a1 = { R(1) }, b = { R(2) };
    s.on_entries(c, T(1));
    CHECK_EQ(s.pending(), 2u);
    CHECK_EQ(s.watermark(), 0u);
    s.on_entries(a1, T(2));
    CHECK_EQ(s.watermark(), 1u);
    s.on_entries(b, T(3));
    CHECK_EQ(s.watermark(), 3u);
    CHECK_EQ(s.anomalies(), 0u);

    receiver_window r(rp());
    r.on_watermark(3);
    r.on_watermark(1);
    CHECK_EQ(r.pccmid(), 3u);
}

// The confirmation of id 3 never arrives: the watermark must stay below it
static void watermark_with_a_hole()
{
    sender_window s(sp());
    for (msg_id id = 1; id <= 5; id++) {
        s.on_sent(id, pl(), T(0));
    }
    std::array<uint64_t, 4> e = { R(1), R(2), R(4), R(5) };
    s.on_entries(e, T(1));
    CHECK_EQ(s.watermark(), 2u); // not 5: id 3 is unconfirmed
    for (int i = 0; i < 20; i++) {
        s.on_entries(e, T(2 + i));
        CHECK(s.watermark() == 2u);
    }
    std::array<uint64_t, 1> three = { R(3) };
    s.on_entries(three, T(30));
    CHECK_EQ(s.watermark(), 5u);
}

// 5. timeout after the receiver delivered; late confirmation
static void timeout_after_delivery()
{
    sender_window s(sp(3));
    s.on_sent(1, pl(), T(0));
    std::vector<int64_t> at;
    for (int64_t t = 1; t <= 3500; t++) {
        auto a = s.poll(T(t));
        if (!a.retransmit.empty()) {
            at.push_back(t);
            CHECK_EQ(a.retransmit[0].attempt, at.size());
        }
        if (!a.events.empty()) {
            CHECK_EQ(t, 3000);
            CHECK(has(a, ev::timeout, 1));
            at.push_back(-t);
        }
    }
    CHECK((at == std::vector<int64_t>{ 200, 600, 1400, -3000 }));
    CHECK_EQ(s.pending(), 0u);
    CHECK_EQ(s.watermark(), 1u);
    std::array<uint64_t, 1> late = { R(1) };
    auto a = s.on_entries(late, T(3500));
    CHECK(a.events.empty());
    CHECK_EQ(a.ignored_entries, 1u);

    // the abandoned message arrives later: stale once the watermark got there
    receiver_window r(rp());
    CHECK(r.classify(1) == receiver_window::verdict::fresh); // watermark not seen yet
    r.on_watermark(1);
    CHECK(r.classify(1) == receiver_window::verdict::stale);

    // max_retries 0: no retransmission at all
    sender_window none(sp(0));
    none.on_sent(1, pl(), T(0));
    auto b = none.poll(T(200));
    CHECK(b.retransmit.empty());
    CHECK(has(b, ev::timeout, 1));
}

// 6. one confirmation: the message ends at it, the entry is repeated until the watermark passes it, the application's
// receive() is no event of the window
static void one_confirmation()
{
    sender_window s(sp());
    receiver_window r(rp());
    s.on_sent(1, pl(), T(0));
    r.accept(1, T(1));
    CHECK_EQ(r.unsent(), 1u);
    auto out = r.poll(T(1), 10);
    CHECK((words(out) == std::vector<uint64_t>{ R(1) }));
    CHECK_EQ(r.unsent(), 0u);

    std::array<uint64_t, 1> rec = { R(1) };
    auto a = s.on_entries(rec, T(2));
    CHECK(has(a, ev::delivered, 1));
    CHECK_EQ(s.pending(), 0u);
    CHECK(s.empty()); // no record of the message is kept
    CHECK(s.next_deadline() == time_point::max());
    CHECK_EQ(s.watermark(), 1u);

    // the entry is sent again until the watermark passes it: after 2d, then 4d, 8d, 16d
    std::vector<int64_t> sends;
    for (int64_t t = 2; t <= 3100; t++) {
        for (auto& o : r.poll(T(t), 10)) {
            CHECK_EQ(o.word, R(1));
            sends.push_back(t);
        }
    }
    CHECK((sends == std::vector<int64_t>{ 201, 601, 1401, 3001 }));
    CHECK(!r.empty());
    r.on_watermark(1);
    CHECK(r.empty());
    CHECK(r.poll(T(100'000), 10).empty());

    // a second entry for the finished message, and an entry of a type that is not one, are ignored
    a = s.on_entries(rec, T(300));
    CHECK(a.events.empty());
    CHECK_EQ(a.ignored_entries, 1u);
    std::array<uint64_t, 1> unassigned = { wire::make_entry(0x08, 1) };
    s.on_sent(2, pl(), T(400));
    a = s.on_entries(unassigned, T(401));
    CHECK(a.events.empty());
    CHECK_EQ(a.ignored_entries, 1u);
    CHECK_EQ(s.pending(), 1u);

    // a restart ends what is pending and nothing else: the finished message left nothing behind
    a = s.abandon_all(T(500));
    CHECK_EQ(a.events.size(), 1u);
    CHECK(has(a, ev::peer_restarted, 2));
}

// 7. the repeats of an entry have their own base (config::confirmation_repeat_delay), which the configuration takes from
// peer_heartbeat_delay when it is 0
static void repeat_delay()
{
    receiver_window::params p = rp();
    p.repeat_delay = ms(300);
    receiver_window r(p);
    r.accept(1, T(1));
    std::vector<int64_t> sends;
    for (int64_t t = 1; t <= 4300; t++) {
        for (auto& o : r.poll(T(t), 10)) {
            CHECK_EQ(o.word, R(1));
            sends.push_back(t);
        }
    }
    CHECK((sends == std::vector<int64_t>{ 1, 601, 1801, 4201 }));

    CHECK(config{}.confirmation_repeat_base() == ms(100));
    CHECK(config::from_string("peer_heartbeat_delay=40ms").confirmation_repeat_base() == ms(40));
    CHECK(config::from_string("peer_heartbeat_delay=40ms;confirmation_repeat_delay=300ms").confirmation_repeat_base() ==
          ms(300));
}

static void misuse()
{
    sender_window s(sp());
    s.on_sent(5, pl(), T(0));
    s.on_sent(3, pl(), T(0)); // not increasing: counted, ignored
    CHECK_EQ(s.anomalies(), 1u);
    CHECK_EQ(s.pending(), 1u);
    CHECK_EQ(s.watermark(), 4u);
    CHECK_EQ(s.watermark(), 4u);
}

// The backoff schedule is capped.
static void backoff_cap()
{
    CHECK(backoff(ms(100), 0, 6) == ms(100));
    CHECK(backoff(ms(100), 3, 6) == ms(800));
    CHECK(backoff(ms(100), 6, 6) == ms(6400));
    CHECK(backoff(ms(100), 30, 6) == ms(6400));
    CHECK(backoff(ms(100), 30, 0) == ms(100));
    CHECK(backoff(ms(100), 30, 16) == ms(6553600));
}

int main()
{
    lost_data();
    lost_confirmation();
    duplicate_data();
    reordered();
    watermark_with_a_hole();
    timeout_after_delivery();
    one_confirmation();
    repeat_delay();
    misuse();
    backoff_cap();
    return CHECK_RESULT();
}
