// The pieces of mdp_peer on their own: size and rate syntax, the test payload,
// the verifier's stream accounting, the histogram.
#include "check.h"

#include "histogram.h"
#include "options.h"
#include "payload.h"
#include "verifier.h"

#include <cstring>
#include <random>
#include <string>

using namespace peer;

static bool throws(auto f)
{
    try {
        f();
    } catch (const std::invalid_argument&) {
        return true;
    }
    return false;
}

static void sizes()
{
    CHECK_EQ(parse_bytes("64"), 64u);
    CHECK_EQ(parse_bytes("1KiB"), 1024u);
    CHECK_EQ(parse_bytes("4MiB"), 4u << 20);
    CHECK_EQ(parse_bytes("1.5KiB"), 1536u);
    CHECK(throws([] { parse_bytes("1XB"); }));
    CHECK(throws([] { parse_bytes("0"); }));
    CHECK(throws([] { parse_bytes("5GiB"); }));

    std::mt19937_64 rng(1);
    auto fixed = size_spec::parse("1KiB");
    CHECK_EQ(fixed.sample(rng), 1024u);
    CHECK_EQ(fixed.min(), 1024u);
    CHECK_EQ(fixed.max(), 1024u);

    auto list = size_spec::parse("64,1KiB,4MiB");
    CHECK_EQ(list.min(), 64u);
    CHECK_EQ(list.max(), 4u << 20);
    int seen[3] = {};
    for (int i = 0; i < 600; i++) {
        uint64_t v = list.sample(rng);
        CHECK(v == 64 || v == 1024 || v == (4u << 20));
        seen[v == 64 ? 0 : v == 1024 ? 1 : 2]++;
    }
    CHECK(seen[0] > 100 && seen[1] > 100 && seen[2] > 100);

    auto range = size_spec::parse("100-200");
    for (int i = 0; i < 200; i++) {
        uint64_t v = range.sample(rng);
        CHECK(v >= 100 && v <= 200);
    }
    CHECK(throws([] { size_spec::parse("200-100"); }));

    auto mix = size_spec::parse("64:90,1MiB:10");
    int big = 0;
    for (int i = 0; i < 2000; i++) {
        big += mix.sample(rng) == (1u << 20);
    }
    CHECK(big > 140 && big < 260);
    CHECK(mix.mean() > 100000 && mix.mean() < 110000);
    CHECK(throws([] { size_spec::parse("64:90,1KiB"); }));
    CHECK(throws([] { size_spec::parse("64:0"); }));

    // The same seed gives the same sequence.
    std::mt19937_64 a(9), b(9);
    for (int i = 0; i < 100; i++) {
        CHECK_EQ(mix.sample(a), mix.sample(b));
    }
}

static void rates()
{
    CHECK_EQ(rate_spec::parse("max").messages_per_second(100, nullptr), 0.0);
    CHECK_EQ(rate_spec::parse("1000msg/s").messages_per_second(100, nullptr), 1000.0);
    CHECK_EQ(rate_spec::parse("50kmsg/s").messages_per_second(100, nullptr), 50000.0);
    CHECK_EQ(rate_spec::parse("800kbps").messages_per_second(100, nullptr), 1000.0);
    CHECK_EQ(rate_spec::parse("10Gbps").messages_per_second(125, nullptr), 1e7);
    auto ref = rate_spec::parse("4000msg/s");
    CHECK_EQ(rate_spec::parse("25%").messages_per_second(100, &ref), 1000.0);
    CHECK(throws([] { rate_spec::parse("25%").messages_per_second(100, nullptr); }));
    CHECK(throws([] { rate_spec::parse("fast"); }));
    CHECK(throws([] { rate_spec::parse("0msg/s"); }));
    CHECK_EQ(parse_duration_ns("500ms"), 500'000'000);
    CHECK_EQ(parse_duration_ns("2s"), 2'000'000'000);
    CHECK_EQ(parse_duration_ns("1m"), 60'000'000'000);
    CHECK(throws([] { parse_duration_ns("5h"); }));
}

static mdp::buffer message(payload::kind k, uint32_t src, uint64_t seq, size_t size, bool verify = true)
{
    mdp::buffer b(size);
    payload::header h;
    h.k = k;
    h.src = src;
    h.seq = seq;
    h.send_ts = 12345 + seq;
    payload::build(b.span(), h, verify);
    return b;
}

static void payloads()
{
    // CRC-32 of "123456789" is the check value of the standard.
    const char* s = "123456789";
    CHECK_EQ(payload::crc32(0, std::span<const std::byte>(reinterpret_cast<const std::byte*>(s), 9)), 0xCBF43926u);

    for (size_t size : { payload::header_size, payload::header_size + 1, size_t(64), size_t(1000), size_t(4099) }) {
        auto m = message(payload::kind::data, 7, 42, size);
        payload::header h;
        CHECK(payload::check(m.cspan(), true, h) == payload::problem::none);
        CHECK(h.src == 7 && h.seq == 42 && h.size == size && h.k == payload::kind::data && h.send_ts == 12387);
        // every single bit flip is caught
        for (size_t bit = 0; bit < size * 8; bit += (size > 200 ? 37 : 1)) {
            mdp::buffer c(m.cspan());
            c.data()[bit / 8] ^= std::byte(1u << (bit % 8));
            payload::header g;
            CHECK(payload::check(c.cspan(), true, g) != payload::problem::none);
        }
    }
    auto m = message(payload::kind::data, 1, 1, 100);
    payload::header h;
    CHECK(payload::check(m.cspan().first(55), true, h) == payload::problem::too_short);
    CHECK(payload::check(m.cspan().first(99), true, h) == payload::problem::bad_size);
    // without verification only the header is looked at
    auto u = message(payload::kind::data, 1, 1, 100, false);
    CHECK(payload::check(u.cspan(), false, h) == payload::problem::none);
    CHECK(payload::check(u.cspan(), true, h) != payload::problem::none);
    // the fill depends on source and sequence
    auto a = message(payload::kind::data, 1, 1, 200), b = message(payload::kind::data, 1, 2, 200);
    CHECK(std::memcmp(a.data() + 60, b.data() + 60, 100) != 0);
}

static void streams()
{
    verifier v(true);
    payload::header h;
    auto feed = [&](uint32_t src, uint64_t seq, size_t size = 100, payload::kind k = payload::kind::data) {
        auto m = message(k, src, seq, size);
        return v.check(src, m.cspan(), h);
    };
    CHECK(feed(1, 1) == verdict::ok);
    CHECK(feed(1, 3) == verdict::ok); // out of order
    CHECK(feed(1, 3) == verdict::duplicate);
    CHECK(feed(1, 1) == verdict::duplicate);
    CHECK(feed(2, 1) == verdict::ok); // another source
    auto t = v.totals();
    CHECK_EQ(t.ok, 3u);
    CHECK_EQ(t.duplicates, 2u);
    CHECK_EQ(v.streams().at({ 1, 0 }).missing(), 1u); // seq 2

    CHECK(feed(1, 2) == verdict::ok);
    CHECK_EQ(v.streams().at({ 1, 0 }).missing(), 0u);
    CHECK(!v.complete(1)); // nobody announced the end yet

    // end of stream: the announced count is the truth
    {
        mdp::buffer e(payload::header_size);
        payload::header eh;
        eh.k = payload::kind::eos;
        eh.src = 1;
        eh.ref_seq = 5;
        payload::build(e.span(), eh, true);
        CHECK(v.check(1, e.cspan(), h) == verdict::control);
        CHECK(!v.complete(1));
        CHECK_EQ(v.streams().at({ 1, 0 }).missing(), 2u);
        CHECK(feed(1, 5) == verdict::ok);
        CHECK(feed(1, 4) == verdict::ok);
        CHECK(v.complete(1));
        CHECK(!v.complete(2));                  // source 2 never ended
        CHECK(feed(1, 6) == verdict::mismatch); // beyond the announced end
    }
    // a damaged message is a mismatch and stands for one missing message
    {
        auto m = message(payload::kind::data, 3, 1, 100);
        m.data()[70] ^= std::byte(1);
        CHECK(v.check(3, m.cspan(), h) == verdict::mismatch);
    }
    // a peer changing its source number
    verifier w(true);
    auto m1 = message(payload::kind::data, 1, 1, 100), m2 = message(payload::kind::data, 2, 1, 100);
    CHECK(w.check(5, m1.cspan(), h) == verdict::ok);
    CHECK(w.check(5, m2.cspan(), h) == verdict::mismatch);
    // responses are a stream of their own
    CHECK(w.check(5, message(payload::kind::response, 1, 1, 100).cspan(), h) == verdict::ok);
    // a repeated end marker
    verifier x(true);
    mdp::buffer e(payload::header_size);
    payload::header eh;
    eh.k = payload::kind::eos;
    eh.src = 9;
    payload::build(e.span(), eh, true);
    CHECK(x.check(1, e.cspan(), h) == verdict::control);
    CHECK(x.check(1, e.cspan(), h) == verdict::duplicate);
}

static void histograms()
{
    histogram h;
    for (uint64_t v = 1; v <= 1000; v++) {
        h.record(v * 1000);
    }
    CHECK_EQ(h.count(), 1000u);
    CHECK_EQ(h.max(), 1'000'000u);
    auto near = [](uint64_t got, double want) { return got >= want * 0.88 && got <= want * 1.13; };
    CHECK(near(h.quantile(0.5), 500'000));
    CHECK(near(h.quantile(0.99), 990'000));
    CHECK_EQ(h.quantile(1.0), 1'000'000u);
    histogram empty;
    CHECK_EQ(empty.quantile(0.5), 0u);
    histogram one;
    one.record(5);
    CHECK_EQ(one.quantile(0.999), 5u);
}

int main()
{
    sizes();
    rates();
    payloads();
    streams();
    histograms();
    return CHECK_RESULT();
}
