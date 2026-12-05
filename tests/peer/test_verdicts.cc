// The run-level verdicts (src/peer/verdicts.h): every rule on constructed evidence, the memory and clock series on
// recorded-shape data, the JSON round trip, scale invariance (no verdict depends on how fast the machine ran), and the
// receiver's stream accounting against the oracle (tests/oracle/oracle.h) on random fault patterns.
#include "check.h"
#include "oracle/oracle.h"

#include "payload.h"
#include "series.h"
#include "verdicts.h"
#include "verifier.h"

#include "mdp/buffer.h"
#include "mdp/config.h"

#include <cstdio>
#include <format>
#include <limits>
#include <random>
#include <string>

using namespace peer;

namespace {

constexpr uint64_t MiB = 1024 * 1024;

// A clean receiver that got 30000 messages of 4 KiB, with a flat series of 20 samples.
run_evidence clean_receiver()
{
    run_evidence e;
    e.role = "receiver";
    e.verify = true;
    e.receives_load = true;
    e.completion_defined = true;
    e.expect_sources = 1;
    e.expected_sources_met = true;
    e.rx_messages = 30001;
    e.rx_verified = 30000;
    e.rx_control = 1;
    e.lib_messages_delivered = 30001;
    e.drain_completed = true;
    e.library_quiet = true;
    e.limit_rx_queue = 100000;
    e.limit_reassembly_bytes = 4 * MiB;
    e.limit_incomplete_messages = 1024;
    e.limit_enqueued_messages = 100000;
    e.rss_slack_bytes = 16 * MiB;
    e.message_bytes_mean = 4096;
    e.message_bytes_max = 4096;
    e.clock_step_limit_ns = 50'000'000;
    e.rss_available = true;
    for (uint64_t i = 0; i < 20; i++) {
        sample s;
        s.mono_ns = 1'000'000'000 + i * 10'000'000;
        s.real_ns = 1'700'000'000'000'000'000ull + i * 10'000'000;
        s.progress = i * 1500;
        s.rss_bytes = 10 * MiB + (i % 3) * 4096;
        s.peers = 1;
        e.series.push_back(s);
    }
    return e;
}

// A clean sender: 30000 messages and the end marker, all confirmed.
run_evidence clean_sender()
{
    run_evidence e = clean_receiver();
    e.role = "sender";
    e.receives_load = false;
    e.expect_sources = 0;
    e.expected_sources_met = true;
    e.rx_messages = e.rx_verified = e.rx_control = e.lib_messages_delivered = 0;
    e.app_sent = 30001;
    e.app_confirmed = 30001;
    e.lib_confirmed_received = 30001;
    return e;
}

std::string status(const verdict_document& d, const char* name)
{
    return verdict_by_name(d.verdicts, name).status;
}

// The verdicts that are not `pass` or `not_applicable`.
std::string failing(const verdict_document& d)
{
    std::string out;
    for (const auto& n : d.failed) {
        out += (out.empty() ? "" : ",") + n;
    }
    return out;
}

void clean_runs_pass()
{
    auto r = evaluate(clean_receiver());
    CHECK_EQ(failing(r), "");
    CHECK(r.eligible);
    CHECK_EQ(exit_status_of(r), 0);
    CHECK_EQ(failure_text(r), "");
    for (const auto& n : verdict_names()) {
        CHECK_EQ(verdict_by_name(r.verdicts, n).status, "pass");
    }
    auto s = evaluate(clean_sender());
    CHECK(s.eligible);
    CHECK_EQ(status(s, "integrity"), "not_applicable");
    CHECK_EQ(status(s, "unique_delivery"), "not_applicable");
    CHECK_EQ(status(s, "loss_accounting"), "pass");
    CHECK_EQ(verdict_names().size(), size_t{ 7 });
}

void each_rule_fails_alone()
{
    struct row
    {
        const char* what;
        const char* verdict; // the verdict that must fail, and no other
        void (*apply)(run_evidence&);
    };
    const row rows[] = {
        { "a message failed verification",
          "integrity",
          [](run_evidence& e) { e.rx_mismatches = 3, e.rx_messages += 3, e.lib_messages_delivered += 3; } },
        { "a duplicate",
          "unique_delivery",
          [](run_evidence& e) { e.rx_duplicates = 2, e.rx_messages += 2, e.lib_messages_delivered += 2; } },
        { "a gap", "unique_delivery", [](run_evidence& e) { e.rx_missing = 5; } },
        { "received messages unaccounted for",
          "loss_accounting",
          [](run_evidence& e) {
              e.rx_messages += 1;
              e.lib_messages_delivered += 1;
          } },
        { "the library handed out more than the application got",
          "loss_accounting",
          [](run_evidence& e) { e.lib_messages_delivered += 4; } },
        { "more responses than requests",
          "loss_accounting",
          [](run_evidence& e) { e.responses_received = 5, e.requests_sent = 4; } },
        { "a message given up",
          "loss_accounting",
          [](run_evidence& e) {
              e.app_sent = 10, e.app_timed_out = 1, e.app_confirmed = 9, e.lib_timed_out = 1, e.lib_confirmed_received = 9;
          } },
        { "a message ended by a restart",
          "loss_accounting",
          [](run_evidence& e) {
              e.app_sent = 10, e.app_restarted = 1, e.app_confirmed = 9, e.lib_peer_restarted = 1, e.lib_confirmed_received = 9;
          } },
        { "a message outstanding after the drain",
          "loss_accounting",
          [](run_evidence& e) {
              e.app_sent = 10, e.app_confirmed = 9, e.outstanding_at_stop = 1, e.lib_confirmed_received = 9;
          } },
        { "an outcome the application did not count",
          "loss_accounting",
          [](run_evidence& e) { e.app_sent = 10, e.app_confirmed = 10, e.lib_confirmed_received = 11; } },
        { "a sent message nobody accounts for",
          "loss_accounting",
          [](run_evidence& e) { e.app_sent = 10, e.app_confirmed = 9, e.lib_confirmed_received = 9; } },
        { "the drain did not complete", "eventual_completion", [](run_evidence& e) { e.drain_completed = false; } },
        { "the library was not quiet", "eventual_completion", [](run_evidence& e) { e.library_quiet = false; } },
        { "an expected source did not end", "eventual_completion", [](run_evidence& e) { e.expected_sources_met = false; } },
        { "a gauge above zero after the drain",
          "eventual_completion",
          [](run_evidence& e) { e.drain_pending_transmissions = 1; } },
        { "reassembly left",
          "eventual_completion",
          [](run_evidence& e) { e.drain_reassembly_bytes = 100, e.drain_incomplete_messages = 1; } },
        { "the library stopped", "no_library_failure", [](run_evidence& e) { e.library_failed = true; } },
        { "a failed send", "no_library_failure", [](run_evidence& e) { e.library_errors = "send failed: stopped"; } },
        { "a window anomaly", "no_library_failure", [](run_evidence& e) { e.lib_window_anomalies = 1; } },
        { "a queue above its limit",
          "bounded_memory",
          [](run_evidence& e) { e.series[7].delivery_queue_length = e.limit_rx_queue + 1; } },
        { "reassembly above its limit",
          "bounded_memory",
          [](run_evidence& e) { e.series[7].reassembly_bytes = e.limit_reassembly_bytes + 1; } },
        { "memory above the hard limit", "bounded_memory", [](run_evidence& e) { e.rss_limit_bytes = 8 * MiB; } },
        { "the real-time clock stepped forward",
          "clock_sane",
          [](run_evidence& e) {
              for (size_t i = 10; i < e.series.size(); i++)
                  e.series[i].real_ns += 3'600'000'000'000ull;
          } },
        { "the real-time clock stepped back",
          "clock_sane",
          [](run_evidence& e) {
              for (size_t i = 10; i < e.series.size(); i++)
                  e.series[i].real_ns -= 2'000'000'000ull;
          } },
        { "the monotonic clock went backwards", "clock_sane", [](run_evidence& e) { e.series[5].mono_ns -= 50'000'000; } },
    };
    for (const auto& r : rows) {
        run_evidence e = clean_receiver();
        r.apply(e);
        auto d = evaluate(e);
        if (failing(d) != r.verdict) {
            std::fprintf(stderr, "rule \"%s\": failed {%s}, wanted {%s}\n", r.what, failing(d).c_str(), r.verdict);
        }
        CHECK_EQ(failing(d), std::string(r.verdict));
        CHECK(!d.eligible);
        CHECK_EQ(exit_status_of(d), 1);
        CHECK(!failure_text(d).empty());
    }
}

void unavailable_and_not_applicable()
{
    // Verification off: nothing was checked, nothing is claimed; the run is not eligible, the exit status stays 0.
    run_evidence e = clean_receiver();
    e.verify = false;
    auto d = evaluate(e);
    CHECK_EQ(status(d, "integrity"), "unavailable");
    CHECK_EQ(status(d, "unique_delivery"), "unavailable");
    CHECK(!d.eligible);
    CHECK_EQ(exit_status_of(d), 0);
    CHECK_EQ(d.unavailable.size(), size_t{ 2 });

    // A receiver that waits for nobody has no end to reach.
    e = clean_receiver();
    e.completion_defined = false;
    e.expect_sources = 0;
    e.drain_pending_transmissions = 7;
    d = evaluate(e);
    CHECK_EQ(status(d, "eventual_completion"), "not_applicable");
    CHECK(d.eligible);

    // Memory that cannot be read, a series too short for a fit: not claimed, not failed.
    e = clean_receiver();
    e.rss_available = false;
    d = evaluate(e);
    CHECK_EQ(status(d, "bounded_memory"), "unavailable");
    CHECK(d.eligible);
    e = clean_receiver();
    e.series.resize(5);
    CHECK_EQ(status(evaluate(e), "bounded_memory"), "unavailable");
    CHECK_EQ(status(evaluate(e), "clock_sane"), "pass");
    e.series.resize(1);
    CHECK_EQ(status(evaluate(e), "clock_sane"), "unavailable");
    e = clean_receiver();
    for (auto& s : e.series) {
        s.progress /= 100; // 285 messages of progress
    }
    CHECK_EQ(status(evaluate(e), "bounded_memory"), "unavailable");
    // a limit broken is a failure even where the growth cannot be judged
    e.series[3].incomplete_messages = e.limit_incomplete_messages + 1;
    CHECK_EQ(status(evaluate(e), "bounded_memory"), "fail");
    e = clean_receiver();
    e.rss_available = false;
    e.series[3].incomplete_messages = e.limit_incomplete_messages + 1;
    CHECK_EQ(status(evaluate(e), "bounded_memory"), "fail");
}

// Resident memory over the last third of the progress: a leak is caught, growth the gauges explain is not.
void memory_series()
{
    // 60 samples over 60000 messages; `rss(i)` is the memory at sample i.
    auto make = [](auto rss, auto queue) {
        run_evidence e = clean_receiver();
        e.series.clear();
        for (uint64_t i = 0; i < 60; i++) {
            sample s;
            s.mono_ns = 1'000'000'000 + i * 10'000'000;
            s.real_ns = 1'700'000'000'000'000'000ull + i * 10'000'000;
            s.progress = i * 1000;
            s.rss_bytes = rss(i);
            s.delivery_queue_length = queue(i);
            s.peers = 1;
            e.series.push_back(s);
        }
        return e;
    };
    auto none = [](uint64_t) { return uint64_t{ 0 }; };

    // flat with allocator noise: passes
    auto flat = make([](uint64_t i) { return 20 * MiB + (i * 7919 % 13) * 65536; }, none);
    CHECK_EQ(status(evaluate(flat), "bounded_memory"), "pass");
    // start-up growth before the last third does not count
    auto warm = make([](uint64_t i) { return i < 30 ? 10 * MiB + i * MiB : 40 * MiB; }, none);
    CHECK_EQ(status(evaluate(warm), "bounded_memory"), "pass");
    // a leak of 4 KiB a message: 20000 messages in the last third = 78 MiB
    auto leak = make([](uint64_t i) { return 20 * MiB + i * 1000 * 4096; }, none);
    auto d = evaluate(leak);
    CHECK_EQ(status(d, "bounded_memory"), "fail");
    CHECK(verdict_by_name(d.verdicts, "bounded_memory").detail.find("grows") != std::string::npos);
    // the same growth with the queue holding the messages: explained by the gauge (4096 + 256 bytes each), passes
    auto queued = make([](uint64_t i) { return 20 * MiB + i * 1000 * (4096 + 256); }, [](uint64_t i) { return i * 1000; });
    CHECK_EQ(status(evaluate(queued), "bounded_memory"), "pass");
    // a queue that fills and then drains while the allocator keeps its memory: the high-water mark explains it, not
    // the present length (the same run that kept the memory and leaked on top is still found)
    auto drained = make([](uint64_t i) { return 20 * MiB + std::min<uint64_t>(i, 30) * 1000 * (4096 + 256); },
                        [](uint64_t i) { return i <= 30 ? i * 1000 : (i < 40 ? 30000 : 0); });
    CHECK_EQ(status(evaluate(drained), "bounded_memory"), "pass");
    auto drained_leak = make(
        [](uint64_t i) {
            return 20 * MiB + std::min<uint64_t>(i, 30) * 1000 * (4096 + 256) + (i > 40 ? (i - 40) * 1000 * 4096 : 0);
        },
        [](uint64_t i) { return i <= 30 ? i * 1000 : (i < 40 ? 30000 : 0); });
    CHECK_EQ(status(evaluate(drained_leak), "bounded_memory"), "fail");
    // a leak that stops in the first two thirds is not growth of the last third
    auto stopped = make([](uint64_t i) { return 20 * MiB + std::min<uint64_t>(i, 30) * 4 * MiB; }, none);
    CHECK_EQ(status(evaluate(stopped), "bounded_memory"), "pass");
    // a leak in the drain after the last message: progress stops, memory keeps growing at the last progress value
    auto late = make([](uint64_t i) { return 20 * MiB + (i > 50 ? (i - 50) * 8 * MiB : 0); }, none);
    for (uint64_t i = 51; i < 60; i++) {
        late.series[i].progress = late.series[50].progress + (i - 50); // a message or so more
    }
    CHECK_EQ(status(evaluate(late), "bounded_memory"), "fail");

    // The library's confirmation entries (confirmation_entry_bytes each) follow the rate of the sender, not a configured
    // count: the gauge rises over the first half, stays, and falls over the last third (the flood ends), while the
    // allocator keeps the memory. The entries explain the memory (the hard bound included: it is far above the
    // configured limits); the same shape without the gauge is a failure, and a leak on top of it is still found.
    auto confirmations = [&](auto leak_bytes_per_message, bool with_gauge) {
        auto e = make(
            [&](uint64_t i) {
                return 6 * MiB + std::min<uint64_t>(i, 30) * 50000 * confirmation_entry_bytes +
                       leak_bytes_per_message * (i > 40 ? (i - 40) * 1000 : 0);
            },
            none);
        e.message_bytes_mean = e.message_bytes_max = 64; // a flood of small messages: the hard bound is about 87 MiB
        for (uint64_t i = 0; i < 60 && with_gauge; i++) {
            e.series[i].pending_confirmations = i <= 30 ? i * 50000 : (i < 40 ? 1'500'000 : 1'500'000 - (i - 40) * 20000);
        }
        return e;
    };
    CHECK_EQ(status(evaluate(confirmations(0, true)), "bounded_memory"), "pass");
    CHECK_EQ(status(evaluate(confirmations(0, false)), "bounded_memory"), "fail");
    auto leaking = evaluate(confirmations(4096, true));
    CHECK_EQ(status(leaking, "bounded_memory"), "fail");
    CHECK(verdict_by_name(leaking.verdicts, "bounded_memory").detail.find("grows") != std::string::npos);
    // an explicit limit on the resident memory is a limit on the memory itself, the entries included
    auto limited = confirmations(0, true);
    limited.rss_limit_bytes = 100 * MiB;
    CHECK_EQ(status(evaluate(limited), "bounded_memory"), "fail");

    // The slack is the stated one: growth just under it passes, just over fails.
    auto edge = [&](uint64_t bytes_in_third) {
        return make([&](uint64_t i) { return i < 40 ? 20 * MiB : 20 * MiB + (i - 40) * bytes_in_third / 19; }, none);
    };
    CHECK_EQ(status(evaluate(edge(10 * MiB)), "bounded_memory"), "pass");
    CHECK_EQ(status(evaluate(edge(40 * MiB)), "bounded_memory"), "fail");
}

// A verdict depends on counts and progress, never on how long the run took: the same run at a tenth of the
// speed, or ten times, gives the same verdicts.
void scale_invariance()
{
    auto leak = [] {
        run_evidence e = clean_receiver();
        e.series.clear();
        for (uint64_t i = 0; i < 60; i++) {
            sample s;
            s.mono_ns = 1'000'000'000 + i * 10'000'000;
            s.real_ns = 1'700'000'000'000'000'000ull + i * 10'000'000;
            s.progress = i * 1000;
            s.rss_bytes = 20 * MiB + i * 1000 * 4096;
            s.peers = 1;
            e.series.push_back(s);
        }
        return e;
    };
    for (uint64_t factor : { 1ull, 10ull, 1000ull }) {
        for (bool slower : { false, true }) {
            run_evidence a = leak(), b = leak(), c = clean_receiver();
            for (run_evidence* e : { &a, &b, &c }) {
                for (auto& s : e->series) {
                    uint64_t t0m = e->series.front().mono_ns, t0r = e->series.front().real_ns;
                    if (slower) {
                        s.mono_ns = t0m + (s.mono_ns - t0m) * factor;
                        s.real_ns = t0r + (s.real_ns - t0r) * factor;
                    } else {
                        s.mono_ns = t0m + (s.mono_ns - t0m) / factor;
                        s.real_ns = t0r + (s.real_ns - t0r) / factor;
                    }
                }
            }
            CHECK_EQ(status(evaluate(a), "bounded_memory"), "fail");
            CHECK_EQ(status(evaluate(c), "bounded_memory"), "pass");
            // the slew of an NTP-disciplined clock, 500 ppm of the interval, is not a step
            for (size_t i = 1; i < b.series.size(); i++) {
                b.series[i].real_ns += (b.series[i].mono_ns - b.series[0].mono_ns) / 2000;
            }
            CHECK_EQ(status(evaluate(b), "clock_sane"), "pass");
            CHECK_EQ(status(evaluate(c), "clock_sane"), "pass");
        }
    }
}

void json_round_trip()
{
    run_evidence e = clean_sender();
    e.library_errors = "send failed: \"stopped\"; line\nbreak";
    e.app_timed_out = 1;
    auto d = evaluate(e);
    std::string text = write_verdicts(d);
    run_evidence back;
    std::string error;
    CHECK(read_evidence(text, back, error));
    CHECK_EQ(error, "");
    CHECK_EQ(back.library_errors, e.library_errors);
    CHECK_EQ(back.series.size(), e.series.size());
    CHECK_EQ(write_verdicts(evaluate(back)), text); // the same evidence, the same document
    CHECK(text.find("\"verdict_schema\":" + std::to_string(MDP_VERDICT_SCHEMA_VERSION)) != std::string::npos);
    CHECK(!read_evidence("{\"evidence\": 5}", back, error));
    CHECK(!error.empty());
}

// The recorder keeps a fixed number of samples, thins the oldest half when full, and reads real clocks and memory.
void series_recording()
{
    uint64_t rss = 0;
    CHECK(read_resident_bytes(rss));
    CHECK(rss > 0);
    uint64_t m1 = 0, r1 = 0, m2 = 0, r2 = 0;
    read_clocks(m1, r1);
    read_clocks(m2, r2);
    CHECK(m2 >= m1);
    CHECK(r1 > 1'600'000'000'000'000'000ull); // after 2020, in nanoseconds
    CHECK(r2 + 5'000'000'000ull > r1 && r1 + 5'000'000'000ull > r2);

    series_recorder rec;
    mdp::stats st;
    const uint64_t base_stride = rec.stride();
    for (uint64_t i = 0; i < 3 * series_recorder::capacity; i++) {
        st.gauges.delivery_queue_length = i;
        rec.take(i * 1024, st);
        CHECK(rec.samples().size() < series_recorder::capacity);
    }
    CHECK(rec.stride() > base_stride);
    CHECK(rec.rss_available());
    const auto& s = rec.samples();
    CHECK_EQ(s.front().progress, uint64_t{ 0 }); // the first sample is kept
    for (size_t i = 1; i < s.size(); i++) {
        CHECK(s[i].progress > s[i - 1].progress);
        CHECK(s[i].mono_ns >= s[i - 1].mono_ns);
        CHECK(s[i].rss_bytes > 0);
    }
    CHECK(s.back().progress >= 2 * series_recorder::capacity * 1024); // and the recent ones
}

// ---- the receiver's accounting against the oracle -------------------------------------------------------------------

mdp::buffer message(payload::kind k, uint32_t src, uint64_t seq, size_t size)
{
    mdp::buffer b(size);
    payload::header h;
    h.k = k;
    h.src = src;
    h.seq = seq;
    payload::build(b.span(), h, true);
    return b;
}

// Seeded streams with drops, duplicates and corrupted copies; the oracle (what was sent, what the application got)
// and the verifier must agree on every count, and the verdicts must follow.
void verifier_against_oracle()
{
    for (uint64_t seed = 1; seed <= 40; seed++) {
        std::mt19937_64 rng(seed);
        auto chance = [&](double p) { return std::uniform_real_distribution<double>(0, 1)(rng) < p; };
        const uint64_t n = 50 + rng() % 400;
        const double p_drop = (seed % 4 == 0) ? 0 : 0.1, p_dup = (seed % 3 == 0) ? 0 : 0.1, p_bad = (seed % 5 == 0) ? 0 : 0.05;
        verifier v(true);
        oracle::reliable_channel channel;
        const uint32_t src = 7;
        const mdp::peer_id from = 3;
        uint64_t dropped = 0, corrupted = 0, duplicated = 0;
        payload::header h;
        for (uint64_t seq = 1; seq <= n; seq++) {
            mdp::buffer m = message(payload::kind::data, src, seq, 57 + rng() % 600);
            channel.sent(from, seq, m.cspan());
            if (chance(p_drop)) {
                dropped++;
                continue;
            }
            if (chance(p_bad)) {
                m.data()[56 + rng() % (m.size() - 56)] ^= std::byte(1 << (rng() % 8));
                corrupted++;
                channel.received(from, seq, m.cspan());
                CHECK(v.check(from, m.cspan(), h) == verdict::mismatch);
                continue;
            }
            const int copies = chance(p_dup) ? 2 : 1;
            duplicated += copies - 1;
            for (int c = 0; c < copies; c++) {
                channel.received(from, seq, m.cspan());
                CHECK(v.check(from, m.cspan(), h) == (c == 0 ? verdict::ok : verdict::duplicate));
            }
        }
        mdp::buffer eos(payload::header_size);
        payload::header eh;
        eh.k = payload::kind::eos;
        eh.src = src;
        eh.ref_seq = n;
        payload::build(eos.span(), eh, true);
        CHECK(v.check(from, eos.cspan(), h) == verdict::control);

        // the oracle's problems, by kind
        uint64_t differs = 0, twice = 0, lost = 0;
        for (const auto& problem : channel.verify(true)) {
            differs += problem.find("payload differs") == 0;
            twice += problem.find("received twice") == 0;
            lost += problem.find("lost") == 0;
        }
        auto t = v.totals();
        uint64_t missing = 0;
        for (const auto& [k, s] : v.streams()) {
            missing += s.missing();
        }
        CHECK_EQ(t.mismatches, corrupted);
        CHECK_EQ(differs, corrupted);
        CHECK_EQ(t.duplicates, duplicated);
        CHECK_EQ(twice, duplicated);
        CHECK_EQ(lost, dropped);
        CHECK_EQ(missing, dropped + corrupted); // a damaged message stands for a missing one
        CHECK_EQ(t.ok, n - dropped - corrupted);
        CHECK_EQ(channel.received_count() + dropped, n); // the oracle's set: everything not dropped was handed over

        // the verdicts say what the oracle says
        run_evidence e = clean_receiver();
        e.rx_messages = t.messages;
        e.lib_messages_delivered = t.messages;
        e.rx_verified = t.ok;
        e.rx_mismatches = t.mismatches;
        e.rx_duplicates = t.duplicates;
        e.rx_control = t.eos_sources;
        e.rx_missing = missing;
        auto d = evaluate(e);
        CHECK_EQ(status(d, "integrity") == "fail", differs > 0);
        CHECK_EQ(status(d, "unique_delivery") == "fail", twice + lost + differs > 0);
        CHECK_EQ(status(d, "loss_accounting"), "pass"); // every message handed over is accounted for
        CHECK_EQ(d.eligible, differs + twice + lost == 0);
    }
}

} // namespace

template<class... Args>
std::string printed(const char* format, Args... args)
{
    char buf[400];
    std::snprintf(buf, sizeof(buf), format, args...);
    return buf;
}

// The summaries and the verdicts write numbers with std::format: the same text as printf for the conversions used.
void numbers_as_printf_writes_them()
{
    using limits = std::numeric_limits<double>;
    for (const double v : { 0.0,
                            -0.0,
                            1.0,
                            -1.0,
                            0.5,
                            1.0 / 3,
                            3.14159265358979,
                            100000.0,
                            1000000.0,
                            1234567.0,
                            123456789.0,
                            1234567891.0,
                            1e-4,
                            1e-5,
                            1.5e-7,
                            1e21,
                            2.5e300,
                            limits::min(),
                            limits::denorm_min(),
                            limits::max(),
                            limits::infinity(),
                            -limits::infinity(),
                            limits::quiet_NaN() }) {
        CHECK_EQ(std::format("{:g}", v), printed("%g", v));
        CHECK_EQ(std::format("{:.9g}", v), printed("%.9g", v));
        CHECK_EQ(std::format("{:.2f}", v), printed("%.2f", v));
        CHECK_EQ(std::format("{:.3f}", v), printed("%.3f", v));
    }
    for (const uint64_t v : { uint64_t{ 0 }, uint64_t{ 1 }, uint64_t{ 0xdeadbeef }, uint64_t{ 1 } << 63, ~uint64_t{ 0 } }) {
        CHECK_EQ(std::format("{:016x}", v), printed("%016llx", static_cast<unsigned long long>(v)));
    }
}

int main()
{
    numbers_as_printf_writes_them();
    clean_runs_pass();
    each_rule_fails_alone();
    unavailable_and_not_applicable();
    memory_series();
    scale_invariance();
    json_round_trip();
    series_recording();
    verifier_against_oracle();
    return CHECK_RESULT();
}
