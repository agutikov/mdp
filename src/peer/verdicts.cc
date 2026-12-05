#include "verdicts.h"

#include "units.h"

#include <glaze/glaze.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <format>
#include <iterator>
#include <ranges>
#include <string>
#include <utility>
#include <vector>

namespace peer {

namespace {

constexpr const char* pass = "pass";
constexpr const char* fail = "fail";
constexpr const char* unavailable = "unavailable";
constexpr const char* not_applicable = "not_applicable";

std::string num(uint64_t v)
{
    return std::to_string(v);
}

std::string mib(double bytes)
{
    return std::format("{:.2f} MiB", bytes / static_cast<double>(bytes_per_mib));
}

std::string join(const std::vector<std::string>& v, const char* sep)
{
    std::string out;
    for (const auto& s : v) {
        out += (out.empty() ? "" : sep) + s;
    }
    return out;
}

verdict_result make(const char* status, std::string detail)
{
    return { .status = status, .detail = std::move(detail) };
}

// A verdict that fails with these reasons, or passes with `ok`.
verdict_result by_reasons(const std::vector<std::string>& reasons, std::string ok)
{
    return reasons.empty() ? make(pass, std::move(ok)) : make(fail, join(reasons, "; "));
}

// ---- the verdicts ----------------------------------------------------------------------------------------------

verdict_result integrity(const run_evidence& e)
{
    if (!e.receives_load) {
        return make(not_applicable, "this peer receives no load messages");
    }
    if (!e.verify) {
        return make(unavailable, "payload verification is off");
    }
    std::vector<std::string> why;
    if (e.rx_mismatches != 0U) {
        why.push_back(num(e.rx_mismatches) + " messages failed verification");
    }
    return by_reasons(why, num(e.rx_verified) + " good messages, none failed verification");
}

verdict_result unique_delivery(const run_evidence& e)
{
    if (!e.receives_load) {
        return make(not_applicable, "this peer receives no load messages");
    }
    if (!e.verify) {
        return make(unavailable, "payload verification is off: the sequences are not tracked");
    }
    std::vector<std::string> why;
    if (e.rx_duplicates != 0U) {
        why.push_back(num(e.rx_duplicates) + " duplicate messages");
    }
    if (e.rx_missing != 0U) {
        why.push_back(num(e.rx_missing) + " messages missing");
    }
    return by_reasons(why, num(e.rx_verified) + " messages, each once, no gap");
}

verdict_result loss_accounting(const run_evidence& e)
{
    std::vector<std::string> why;
    // Received: everything the application was handed is one of four things.
    const uint64_t received_parts = e.rx_verified + e.rx_mismatches + e.rx_duplicates + e.rx_control;
    if (e.rx_messages != received_parts) {
        why.push_back("received " + num(e.rx_messages) + " messages but verified " + num(e.rx_verified) + " + failed " +
                      num(e.rx_mismatches) + " + duplicates " + num(e.rx_duplicates) + " + end markers " + num(e.rx_control));
    }
    if (e.lib_messages_delivered != e.rx_messages) {
        why.push_back("the library handed out " + num(e.lib_messages_delivered) + " messages, the application received " +
                      num(e.rx_messages));
    }
    if (e.responses_received > e.requests_sent) {
        why.push_back(num(e.responses_received) + " responses for " + num(e.requests_sent) + " requests");
    }
    // Sent: sent - confirmed - timed out - restarted = outstanding, and nothing is outstanding after the drain.
    const uint64_t ended = e.app_confirmed + e.app_timed_out + e.app_restarted + e.app_refused;
    const uint64_t accounted = ended + e.outstanding_at_stop;
    if (e.app_sent != accounted) {
        why.push_back("sent " + num(e.app_sent) + " messages but confirmed " + num(e.app_confirmed) + " + timed out " +
                      num(e.app_timed_out) + " + ended by a restart " + num(e.app_restarted) + " + refused " +
                      num(e.app_refused) + " + outstanding " + num(e.outstanding_at_stop));
    }
    if (e.outstanding_at_stop != 0U) {
        why.push_back(num(e.outstanding_at_stop) + " messages still outstanding after the drain");
    } else {
        // Every outcome reached the application: the library counted the same.
        if (e.lib_confirmed_received != e.app_confirmed) {
            why.push_back("the library counts " + num(e.lib_confirmed_received) + " confirmations, the application saw " +
                          num(e.app_confirmed));
        }
        if (e.lib_timed_out != e.app_timed_out) {
            why.push_back("the library counts " + num(e.lib_timed_out) + " timeouts, the application saw " +
                          num(e.app_timed_out));
        }
        if (e.lib_refused != e.app_refused) {
            why.push_back("the library counts " + num(e.lib_refused) + " refusals, the application saw " + num(e.app_refused));
        }
        if (e.lib_peer_restarted != e.app_restarted) {
            why.push_back("the library counts " + num(e.lib_peer_restarted) + " restarts, the application saw " +
                          num(e.app_restarted));
        }
    }
    if (e.app_timed_out != 0U) {
        why.push_back(num(e.app_timed_out) + " messages given up by the library (outcome unknown)");
    }
    if (e.app_restarted != 0U) {
        why.push_back(num(e.app_restarted) + " messages ended by a restart of the peer (outcome unknown)");
    }
    if (e.app_refused != 0U) {
        why.push_back(num(e.app_refused) + " messages refused by a closing peer (known not delivered)");
    }
    return by_reasons(why,
                      "sent " + num(e.app_sent) + " = confirmed " + num(e.app_confirmed) +
                          " + timed out 0 + restarted 0 + outstanding 0; received " + num(e.rx_messages) + " = verified " +
                          num(e.rx_verified) + " + failed " + num(e.rx_mismatches) + " + duplicates " + num(e.rx_duplicates) +
                          " + end markers " + num(e.rx_control));
}

// Least squares line y = a + b x; returns b (0 when x does not vary).
double slope(const std::vector<double>& x, const std::vector<double>& y)
{
    const auto n = static_cast<double>(x.size());
    double mx = 0;
    double my = 0;
    for (size_t i = 0; i < x.size(); i++) {
        mx += x[i];
        my += y[i];
    }
    mx /= n;
    my /= n;
    double sxx = 0;
    double sxy = 0;
    for (size_t i = 0; i < x.size(); i++) {
        sxx += (x[i] - mx) * (x[i] - mx);
        sxy += (x[i] - mx) * (y[i] - my);
    }
    return sxx > 0 ? sxy / sxx : 0;
}

// Fewest samples, and least progress (messages), a growth fit is made over.
constexpr size_t fit_min_samples = 9;
constexpr uint64_t fit_min_progress = 1024;
// What one message in a queue or in flight costs besides its payload: its record in the queue and in the peer's tables.
constexpr uint64_t per_message_overhead = 256;

// Growth of the resident memory that the gauges do not explain, once the hard bounds held; `rss_max` is the peak.
verdict_result memory_growth(const run_evidence& e, uint64_t rss_max)
{
    const auto& s = e.series;
    if (s.size() < fit_min_samples) {
        return make(unavailable,
                    "only " + num(s.size()) + " samples (" + num(fit_min_samples) + " needed): no growth is claimed");
    }
    const auto [p0, p1] = std::ranges::minmax(s | std::views::transform(&sample::progress));
    if (p1 - p0 < fit_min_progress) {
        return make(unavailable,
                    "only " + num(p1 - p0) + " messages of progress (" + num(fit_min_progress) +
                        " needed): no growth is claimed");
    }
    // The last third of the progress. What the gauges explain (messages queued or in flight, reassembly, confirmation
    // entries) is taken off. The allocator keeps the memory of what went, so what is explained at a sample is the
    // high-water mark of the gauges' memory up to it, not its present value: a queue that drains does not return its
    // memory to the system, and the memory it kept must not read as growth.
    const double pivot = static_cast<double>(p0) + (2.0 * static_cast<double>(p1 - p0) / 3.0);
    std::vector<double> xs;
    std::vector<double> ys;
    double explained_high = 0;
    for (const sample& x : s) {
        const auto explained = static_cast<double>(
            ((x.delivery_queue_length + x.pending_transmissions) * (e.message_bytes_mean + per_message_overhead)) +
            x.reassembly_bytes + (x.pending_confirmations * confirmation_entry_bytes));
        explained_high = std::max(explained_high, explained);
        if (static_cast<double>(x.progress) < pivot) {
            continue;
        }
        xs.push_back(static_cast<double>(x.progress));
        ys.push_back(static_cast<double>(x.rss_bytes) - explained_high);
    }
    const double span = xs.empty() ? 0 : std::ranges::max(xs) - std::ranges::min(xs);
    if (xs.size() < 3 || span <= 0) {
        return make(unavailable, "no progress over the last third of the run: no growth is claimed");
    }
    const double growth = slope(xs, ys) * span;
    const std::string measured = "unexplained memory grows " + mib(growth) + " over the last third (" + num(xs.size()) +
                                 " samples, " + num(static_cast<uint64_t>(span)) + " messages), limit " +
                                 mib(static_cast<double>(e.rss_slack_bytes));
    if (growth > static_cast<double>(e.rss_slack_bytes)) {
        return make(fail, measured);
    }
    return make(pass, measured + "; peak " + mib(static_cast<double>(rss_max)));
}

verdict_result bounded_memory(const run_evidence& e)
{
    const auto& s = e.series;
    std::vector<std::string> why;
    const auto limit = [&](const char* what, uint64_t value, uint64_t bound, const char* key) {
        if (value > bound) {
            why.emplace_back(std::string(what) + " " + num(value) + " above " + key + " " + num(bound));
        }
    };
    // Hard limits on every sample: the gauges against the configured limits.
    uint64_t peers_max = 1;
    for (const auto& x : s) {
        peers_max = std::max(peers_max, x.peers);
        limit("delivery_queue_length", x.delivery_queue_length, e.limit_rx_queue, "max_rx_queue");
        limit("reassembly_bytes", x.reassembly_bytes, e.limit_reassembly_bytes, "the reassembly limit");
        limit("incomplete_messages", x.incomplete_messages, e.limit_incomplete_messages, "max_incomplete_messages");
    }
    for (const auto& x : s) {
        limit("pending_transmissions",
              x.pending_transmissions,
              e.limit_enqueued_messages * peers_max,
              "max_enqueued_messages x peers");
    }
    if (why.size() > 4) { // the same defect in every sample: say it once more briefly
        why.resize(4);
        why.emplace_back("and more samples above their limits");
    }
    // The resident memory: a hard bound, then growth of what the gauges do not explain.
    if (!e.rss_available) {
        return why.empty() ? make(unavailable, "the resident memory was not readable (/proc/self/statm)")
                           : make(fail, join(why, "; "));
    }
    // What the library keeps for confirmations (entries it sends until the sender's watermark passes them, and
    // repeats of what the application took) is explained by its gauge: its size follows the rate, not a configured
    // count. The allocator keeps the memory of the entries that went, so the memory explained is the high-water mark of
    // the gauge up to the sample, not its present value. An explicit --rss-limit is a limit on the resident memory itself.
    uint64_t held = 0;
    uint64_t rss_max = 0;
    uint64_t unexplained_max = 0;
    for (const sample& x : s) {
        held = std::max(held, x.pending_confirmations * confirmation_entry_bytes);
        rss_max = std::max(rss_max, x.rss_bytes);
        unexplained_max = std::max(unexplained_max, x.rss_bytes - std::min(x.rss_bytes, held));
    }
    if (!s.empty()) {
        const uint64_t first = s.front().rss_bytes;
        const uint64_t bound = (e.rss_limit_bytes != 0U) ? e.rss_limit_bytes
                                                         : first + e.rss_slack_bytes + e.limit_reassembly_bytes +
                                                               ((e.limit_rx_queue + (e.limit_enqueued_messages * peers_max)) *
                                                                (e.message_bytes_max + per_message_overhead));
        const uint64_t judged = (e.rss_limit_bytes != 0U) ? rss_max : unexplained_max;
        if (judged > bound) {
            why.push_back("resident memory " + mib(static_cast<double>(judged)) +
                          ((e.rss_limit_bytes != 0U) ? "" : " (less the confirmation entries)") + " above the bound " +
                          mib(static_cast<double>(bound)));
        }
    }
    if (!why.empty()) {
        return make(fail, join(why, "; "));
    }
    return memory_growth(e, rss_max);
}

verdict_result eventual_completion(const run_evidence& e)
{
    if (!e.completion_defined) {
        return make(not_applicable, "the peer neither sends nor waits for expected sources: there is no end to reach");
    }
    std::vector<std::string> why;
    if (!e.drain_completed || !e.library_quiet) {
        why.emplace_back(e.drain_completed ? "the drain did not complete (the library was not quiet when stopped)"
                                           : "the drain did not complete");
    }
    if (e.expect_sources > 0 && !e.expected_sources_met) {
        why.emplace_back("fewer sources than expected announced their end");
    }
    const auto gauge = [&](const char* name, uint64_t v) {
        if (v) {
            why.emplace_back(std::string(name) + " " + num(v) + " at the end of the drain");
        }
    };
    gauge("pending_transmissions", e.drain_pending_transmissions);
    gauge("incomplete_messages", e.drain_incomplete_messages);
    gauge("reassembly_bytes", e.drain_reassembly_bytes);
    gauge("delivery_queue_length", e.drain_delivery_queue_length);
    return by_reasons(why, "the drain completed, the gauges are zero and the library stopped quiet");
}

verdict_result no_library_failure(const run_evidence& e)
{
    std::vector<std::string> why;
    if (e.library_failed) {
        why.emplace_back("the library stopped with an error");
    }
    if (!e.library_errors.empty()) {
        why.push_back(e.library_errors);
    }
    if (e.lib_window_anomalies != 0U) {
        why.emplace_back(num(e.lib_window_anomalies) + " window anomalies: the library's own state cannot be trusted");
    }
    return by_reasons(why, "no error, no failed send, no window anomaly");
}

verdict_result clock_sane(const run_evidence& e)
{
    const auto& s = e.series;
    if (s.size() < 2) {
        return make(unavailable, "fewer than 2 clock samples");
    }
    int64_t worst = 0; // the largest |step of real - step of monotonic| beyond the tolerance, ns
    std::vector<std::string> why;
    for (size_t i = 1; i < s.size(); i++) {
        const int64_t dm = static_cast<int64_t>(s[i].mono_ns) - static_cast<int64_t>(s[i - 1].mono_ns);
        const int64_t dr = static_cast<int64_t>(s[i].real_ns) - static_cast<int64_t>(s[i - 1].real_ns);
        if (dm < 0) {
            why.push_back("the monotonic clock went backwards by " + num(static_cast<uint64_t>(-dm)) + " ns between samples " +
                          num(i - 1) + " and " + num(i));
            break;
        }
        const int64_t skew = dr - dm;
        const int64_t tolerance = static_cast<int64_t>(e.clock_step_limit_ns) + (dm / 1000);
        if (std::llabs(skew) > tolerance && std::llabs(skew) > worst) {
            worst = std::llabs(skew);
            why.clear();
            why.emplace_back(
                std::format("the real-time clock stepped {} by {:.3f} ms between samples {} and {} (limit {:.3f} ms)",
                            skew < 0 ? "back" : "forward",
                            static_cast<double>(std::llabs(skew)) / ns_per_ms_d,
                            i - 1,
                            i,
                            static_cast<double>(tolerance) / ns_per_ms_d));
        }
    }
    return by_reasons(why, "no step or backward movement in " + num(s.size()) + " samples");
}

// The names of the verdicts a goodput claim rests on.
bool claim_verdict(const std::string& name)
{
    return name == "integrity" || name == "unique_delivery" || name == "loss_accounting" || name == "eventual_completion" ||
           name == "no_library_failure";
}

} // namespace

const std::vector<std::string>& verdict_names()
{
    static const std::vector<std::string> names = {
#define X(name, desc) #name,
        MDP_VERDICTS(X)
#undef X
    };
    return names;
}

const verdict_result& verdict_by_name(const verdict_set& v, const std::string& name)
{
#define X(n, desc)                                                                                                             \
    if (name == #n) {                                                                                                          \
        return v.n;                                                                                                            \
    }
    MDP_VERDICTS(X)
#undef X
    static const verdict_result none;
    return none;
}

verdict_document evaluate(const run_evidence& e)
{
    verdict_document d;
    d.evidence = e;
#define X(name, desc) d.verdicts.name = name(e);
    MDP_VERDICTS(X)
#undef X
    d.eligible = true;
    for (const auto& name : verdict_names()) {
        const std::string& st = verdict_by_name(d.verdicts, name).status;
        if (st == fail) {
            d.failed.push_back(name);
            d.eligible = false;
        } else if (st == unavailable) {
            d.unavailable.push_back(name);
            if (claim_verdict(name)) {
                d.eligible = false;
            }
        }
    }
    return d;
}

int exit_status_of(const verdict_document& d)
{
    return d.failed.empty() ? 0 : 1;
}

std::string failure_text(const verdict_document& d)
{
    std::vector<std::string> parts;
    parts.reserve(d.failed.size());
    std::ranges::transform(
        d.failed, std::back_inserter(parts), [&](const std::string& name) { return verdict_by_name(d.verdicts, name).detail; });
    return join(parts, "; ");
}

std::string verdict_line(const verdict_document& d)
{
    std::string out;
    for (const auto& name : verdict_names()) {
        out += (out.empty() ? "" : ", ") + name + " " + verdict_by_name(d.verdicts, name).status;
    }
    return out + (d.eligible ? "; eligible for goodput claims" : "; INELIGIBLE for goodput claims");
}

std::string write_verdicts(const verdict_document& d)
{
    std::string out;
    if (glz::write_json(d, out)) {
        return "{}";
    }
    return out;
}

bool read_evidence(const std::string& json, run_evidence& out, std::string& error)
{
    verdict_document d;
    constexpr glz::opts lenient{ .error_on_unknown_keys = false };
    if (const auto ec = glz::read<lenient>(d, json)) {
        error = glz::format_error(ec, json);
        return false;
    }
    out = d.evidence;
    return true;
}

} // namespace peer
