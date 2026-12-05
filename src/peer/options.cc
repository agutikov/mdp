#include "options.h"

#include "mdp/config.h"
#include "mdp/filter.h"
#include "units.h"

#include <CLI/CLI.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cerrno>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <limits>
#include <memory>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace peer {

namespace {

[[noreturn]] void fail(const std::string& what)
{
    throw std::invalid_argument(what);
}

std::string lower(std::string s)
{
    std::ranges::transform(s, s.begin(), [](unsigned char c) { return std::tolower(c); });
    return s;
}

// NOLINTBEGIN(cppcoreguidelines-avoid-magic-numbers): k, M, G of the decimal system
double decimal_multiplier(char suffix)
{
    switch (suffix) {
        case 'k':
            return 1e3;
        case 'm':
            return 1e6;
        default: // 'g'
            return 1e9;
    }
}
// NOLINTEND(cppcoreguidelines-avoid-magic-numbers)

pattern pattern_of(const std::string& name)
{
    if (name == "bi") {
        return pattern::bi;
    }
    return name == "reqresp" ? pattern::reqresp : pattern::uni;
}

// A number at the start of `text`; `used` is the length of it.
double leading_number(const std::string& text, size_t& used, const std::string& what)
{
    if (text.empty() || ((std::isdigit(static_cast<unsigned char>(text[0])) == 0) && text[0] != '.')) {
        fail("expected a number in " + what + " '" + text + "'");
    }
    char* end = nullptr;
    const double v = std::strtod(text.c_str(), &end);
    used = static_cast<size_t>(end - text.c_str());
    if (!(v >= 0) || !std::isfinite(v)) {
        fail("bad number in " + what + " '" + text + "'");
    }
    return v;
}

int64_t parse_int(const std::string& text, const std::string& what)
{
    char* end = nullptr;
    errno = 0;
    const long long v = std::strtoll(text.c_str(), &end, 10); // NOLINT(cppcoreguidelines-avoid-magic-numbers): radix
    if (text.empty() || *end != 0 || errno != 0) {
        fail("expected an integer for " + what + ", got '" + text + "'");
    }
    return v;
}

double parse_double(const std::string& text, const std::string& what)
{
    char* end = nullptr;
    const double v = std::strtod(text.c_str(), &end);
    if (text.empty() || *end != 0 || !(v >= 0)) {
        fail("expected a non-negative number for " + what + ", got '" + text + "'");
    }
    return v;
}

constexpr double seconds_per_minute = 60;
constexpr size_t most_digits = 15; // a whole number of that many digits is exact also in a double

} // namespace

uint64_t parse_bytes(const std::string& text)
{
    // CLI11's size syntax: a whole number with an optional B, K/KiB, M/MiB, G/GiB ... suffix (1024-based).
    std::string v = text;
    try {
        const std::string err = CLI::AsSizeValue(false)(v);
        if (!err.empty()) {
            fail(err);
        }
    } catch (const CLI::Error& e) {
        fail("bad size '" + text + "': " + e.what());
    }
    const double bytes = std::strtod(v.c_str(), nullptr);
    if (bytes < 1 || bytes > std::numeric_limits<uint32_t>::max()) {
        fail("size '" + text + "' out of range (1 B .. 4 GiB - 1)");
    }
    return static_cast<uint64_t>(bytes);
}

int64_t parse_duration_ns(const std::string& text)
{
    size_t used = 0;
    const double v = leading_number(text, used, "duration");
    const std::string suffix = lower(text.substr(used));
    double ns = 0;
    if (suffix.empty() || suffix == "s") {
        ns = ns_per_s_d;
    } else if (suffix == "ms") {
        ns = ns_per_ms_d;
    } else if (suffix == "us") {
        ns = ns_per_us_d;
    } else if (suffix == "m") {
        ns = seconds_per_minute * ns_per_s_d;
    } else {
        fail("unknown duration suffix in '" + text + "' (us, ms, s, m)");
    }
    return static_cast<int64_t>(v * ns);
}

mdp::fault_rule parse_fault_rule(const std::string& text)
{
    mdp::fault_rule r;
    const size_t at = text.find('@');
    if (at == std::string::npos) {
        fail("fault rule '" + text + "': expected ACTION@FIRST[xCOUNT][/PERIOD][+DELAY]");
    }
    const std::string action = lower(text.substr(0, at));
    if (action == "drop") {
        r.action = mdp::fault_action::drop;
    } else if (action == "dup" || action == "duplicate") {
        r.action = mdp::fault_action::duplicate;
    } else if (action == "delay") {
        r.action = mdp::fault_action::delay;
    } else {
        fail("fault rule '" + text + "': action must be drop, dup or delay");
    }
    std::string rest = text.substr(at + 1);
    if (const size_t plus = rest.find('+'); plus != std::string::npos) {
        r.delay = std::chrono::microseconds(parse_duration_ns(rest.substr(plus + 1)) / ns_per_us);
        rest.resize(plus);
    }
    const auto number = [&](const std::string& s, const char* what) {
        if (s.empty() || s.find_first_not_of("0123456789") != std::string::npos || s.size() > most_digits) {
            fail("fault rule '" + text + "': " + what + " must be a whole number");
        }
        return static_cast<uint64_t>(std::stoull(s));
    };
    if (const size_t slash = rest.find('/'); slash != std::string::npos) {
        r.period = number(rest.substr(slash + 1), "the period");
        rest.resize(slash);
    }
    if (const size_t x = rest.find('x'); x != std::string::npos) {
        r.count = number(rest.substr(x + 1), "the count");
        rest.resize(x);
    }
    r.first = number(rest, "the first position");
    if (r.first < 1 || r.count < 1 || (r.period != 0 && r.period < r.count)) {
        fail("fault rule '" + text + "': positions count from 1, the count is at least 1 and not above the period");
    }
    if (r.action == mdp::fault_action::delay && r.delay.count() <= 0) {
        fail("fault rule '" + text + "': delay needs a time (+100ms)");
    }
    return r;
}

size_spec size_spec::parse(const std::string& text)
{
    size_spec s;
    s.text_ = text;
    if (text.empty()) {
        fail("empty --size");
    }
    std::vector<std::string> parts;
    {
        std::istringstream in(text);
        std::string item;
        while (std::getline(in, item, ',')) {
            parts.push_back(item);
        }
    }
    const bool weighted = text.contains(':');
    if (!weighted && parts.size() == 1 && parts[0].contains('-')) {
        const auto dash = parts[0].find('-');
        s.range_ = true;
        s.lo_ = parse_bytes(parts[0].substr(0, dash));
        s.hi_ = parse_bytes(parts[0].substr(dash + 1));
        if (s.lo_ > s.hi_) {
            fail("--size range '" + text + "' is empty");
        }
        return s;
    }
    for (const auto& p : parts) {
        size_item it;
        const auto colon = p.find(':');
        if (weighted && colon == std::string::npos) {
            fail("--size '" + text + "': every entry of a weighted mix needs :weight");
        }
        it.size = parse_bytes(p.substr(0, colon));
        if (colon != std::string::npos) {
            it.weight = parse_double(p.substr(colon + 1), "size weight");
        }
        if (!(it.weight > 0)) {
            fail("--size '" + text + "': weights must be positive");
        }
        s.items_.push_back(it);
    }
    return s;
}

uint64_t size_spec::sample(std::mt19937_64& rng) const
{
    if (range_) {
        return std::uniform_int_distribution<uint64_t>(lo_, hi_)(rng);
    }
    if (items_.size() == 1) {
        return items_[0].size;
    }
    const double total = std::ranges::fold_left(items_, 0.0, [](double sum, const auto& i) { return sum + i.weight; });
    double x = std::uniform_real_distribution<double>(0, total)(rng);
    for (const auto& i : items_) {
        if (x < i.weight) {
            return i.size;
        }
        x -= i.weight;
    }
    return items_.back().size;
}

uint64_t size_spec::min() const
{
    if (range_) {
        return lo_;
    }
    return std::ranges::fold_left(
        items_, items_[0].size, [](uint64_t least, const auto& i) { return std::min(least, i.size); });
}

uint64_t size_spec::max() const
{
    if (range_) {
        return hi_;
    }
    return std::ranges::fold_left(items_, uint64_t{ 0 }, [](uint64_t most, const auto& i) { return std::max(most, i.size); });
}

double size_spec::mean() const
{
    if (range_) {
        return (static_cast<double>(lo_) + static_cast<double>(hi_)) / 2;
    }
    double total = 0;
    double sum = 0;
    for (const auto& i : items_) {
        total += i.weight;
        sum += i.weight * static_cast<double>(i.size);
    }
    return sum / total;
}

rate_spec rate_spec::parse(const std::string& text)
{
    rate_spec r;
    r.text = text;
    const std::string t = lower(text);
    if (t == "max" || t.empty()) {
        r.kind = rate_kind::max;
        return r;
    }
    size_t used = 0;
    double v = leading_number(t, used, "rate");
    std::string rest = t.substr(used);
    double mult = 1;
    // k, M, G of the decimal system ("m" alone is mega here; "msg/s" starts with m as well)
    if (!rest.empty() && (rest[0] == 'k' || rest[0] == 'm' || rest[0] == 'g') && !rest.starts_with("msg/s")) {
        mult = decimal_multiplier(rest[0]);
        rest = rest.substr(1);
    }
    v *= mult;
    if (rest == "msg/s") {
        r.kind = rate_kind::messages_per_s;
    } else if (rest == "bps") {
        r.kind = rate_kind::bits_per_s;
    } else if (rest == "%" && mult == 1) {
        r.kind = rate_kind::percent;
    } else {
        fail("--rate '" + text + "': expected Nmsg/s, Nbps (k, M, G allowed), N% or max");
    }
    if (!(v > 0)) {
        fail("--rate '" + text + "' must be positive");
    }
    r.value = v;
    return r;
}

// NOLINTNEXTLINE(misc-no-recursion): one level, as the reference is asked without a reference of its own
double rate_spec::messages_per_second(double mean_size, const rate_spec* reference) const
{
    switch (kind) {
        case rate_kind::max:
            return 0;
        case rate_kind::messages_per_s:
            return value;
        case rate_kind::bits_per_s:
            return value / bits_per_byte_d / mean_size;
        case rate_kind::percent:
            if ((reference == nullptr) || reference->kind == rate_kind::max || reference->kind == rate_kind::percent) {
                fail("--rate " + text + " needs --reference with a rate (Nmsg/s or Nbps)");
            }
            return reference->messages_per_second(mean_size, nullptr) * value / 100.0;
    }
    return 0;
}

namespace {

destination parse_destination(const std::string& text)
{
    destination d;
    std::string addr = text;
    const auto at = text.find('@');
    if (at != std::string::npos) {
        addr = text.substr(0, at);
        d.weight = parse_double(text.substr(at + 1), "destination weight");
        if (!(d.weight > 0)) {
            fail("--dest '" + text + "': the weight must be positive");
        }
    }
    const auto colon = addr.rfind(':');
    if (colon == std::string::npos) {
        // PORT alone: this host
        if (addr.empty() || addr.find_first_not_of("0123456789") != std::string::npos) {
            fail("--dest '" + text + "': expected addr:port[@weight] or a port");
        }
        d.host = "127.0.0.1";
        d.port = addr;
        return d;
    }
    if (colon == 0 || colon + 1 == addr.size()) {
        fail("--dest '" + text + "': expected addr:port[@weight] or a port");
    }
    d.host = addr.substr(0, colon);
    d.port = addr.substr(colon + 1);
    return d;
}

// HOST:PORT, :PORT, HOST (port chosen by the search) or nothing.
void parse_listen(const std::string& text, options& o)
{
    const auto colon = text.rfind(':');
    const std::string host = colon == std::string::npos ? text : text.substr(0, colon);
    o.listen_host = host.empty() ? "0.0.0.0" : host;
    o.listen_port.reset();
    if (colon != std::string::npos) {
        const std::string port = text.substr(colon + 1);
        if (port.empty()) {
            fail("--listen '" + text + "': expected HOST:PORT, :PORT or HOST");
        }
        int64_t v = parse_int(port, "the --listen port");
        if (v < 0 || std::cmp_greater(v, std::numeric_limits<uint16_t>::max())) {
            fail("--listen '" + text + "': the port must be 0..65535");
        }
        o.listen_port = static_cast<int>(v);
    }
}

std::vector<int> parse_cpu_list(const std::string& text)
{
    std::vector<int> cpus;
    std::istringstream in(text);
    std::string item;
    while (std::getline(in, item, ',')) {
        const auto dash = item.find('-');
        if (dash == std::string::npos) {
            cpus.push_back(static_cast<int>(parse_int(item, "a CPU number")));
        } else {
            const int64_t a = parse_int(item.substr(0, dash), "a CPU number");
            const int64_t b = parse_int(item.substr(dash + 1), "a CPU number");
            for (int64_t c = a; c <= b; c++) {
                cpus.push_back(static_cast<int>(c));
            }
        }
    }
    if (cpus.empty()) {
        fail("empty CPU list");
    }
    for (const int c : cpus) {
        if (c < 0) {
            fail("CPU numbers are not negative");
        }
    }
    return cpus;
}

// A validator that also rewrites its input, from a parser that throws
// std::invalid_argument.
template<class F>
CLI::Validator transformer(const std::string& name, F convert)
{
    return CLI::Validator(
        [convert](std::string& s) -> std::string {
            try {
                s = convert(s);
            } catch (const std::exception& e) {
                return e.what();
            }
            return {};
        },
        name);
}

CLI::Validator bytes_validator()
{
    return transformer("SIZE", [](const std::string& s) { return std::to_string(parse_bytes(s)); });
}

CLI::Validator duration_validator()
{
    return transformer("TIME", [](const std::string& s) { return std::to_string(parse_duration_ns(s)); });
}

// Only checks; the text is kept as given.
template<class F>
CLI::Validator syntax(const std::string& name, F parse)
{
    return transformer(name, [parse](const std::string& s) {
        parse(s);
        return s;
    });
}

// What the command line fills before it is turned into `options`.
struct raw_args
{
    std::vector<std::string> dests;
    std::string listen;
    std::string cpu_app;
    std::string pattern = "uni";
    std::vector<std::string> script;
};

// The keys of the library configuration, as --help lists them.
std::string config_key_names()
{
#define X(name, kind, def, status, desc) #name,
    constexpr std::array keys{ MDP_CONFIG_KEYS(X) };
#undef X
    std::string names;
    for (const char* key : keys) {
        if (!names.empty()) {
            names += ", ";
        }
        names += key;
    }
    return names;
}

std::unique_ptr<CLI::App> make_app(options& o, raw_args& r)
{
    auto app = std::make_unique<CLI::App>("mdp_peer: load generator, receiver and verifier for MDP", "mdp_peer");
    app->set_help_flag("--help", "Print this help and exit");
    app->option_defaults()->multi_option_policy(CLI::MultiOptionPolicy::TakeLast); // a repeated flag: the last wins
    app->footer(
        "Sizes: N, N KiB/MiB/GiB (also K, M, G); times: 500ms, 10s, 2m; rates: Nmsg/s, Nbps (k, M, G decimal), N%, max.");
    const auto bytes = bytes_validator();
    const auto duration = duration_validator();
    const auto prob = CLI::Range(0.0, 1.0);

    const char* identity = "Identity";
    app->add_option("--listen",
                    r.listen,
                    "Local endpoint HOST:PORT, :PORT or HOST. Default 0.0.0.0 with the first free port from --port-base; "
                    "the bound endpoint is printed and written to the summary")
        ->group(identity)
        ->check(syntax("HOST[:PORT]", [](const std::string& s) {
            options scratch;
            parse_listen(s, scratch);
        }));
    app->add_option("--port-base", o.port_base, "First port tried when --listen has no port")
        ->group(identity)
        ->capture_default_str()
        ->check(CLI::Range(1, int{ std::numeric_limits<uint16_t>::max() }));
    app->add_option("--port-tries", o.port_tries, "How many consecutive ports are tried from --port-base")
        ->group(identity)
        ->capture_default_str()
        ->check(CLI::Range(1, int{ std::numeric_limits<uint16_t>::max() }));
    app->add_option(
           "--config", o.config_text, "Library configuration: key=value pairs separated by , or ;. Keys: " + config_key_names())
        ->group(identity);
    app->add_option("--sockbuf", o.sockbuf, "Kernel send and receive buffer of the socket (SIZE)")
        ->group(identity)
        ->transform(bytes);
    app->add_option("--block-size",
                    o.block_size,
                    "Payload of a full datagram: 1KiB (MTU 1500), 4KiB or 8KiB (MTU 9000); both peers the same")
        ->group(identity)
        ->transform(bytes)
        ->check(CLI::IsMember({ 1024, 4096, 8192 })); // NOLINT(cppcoreguidelines-avoid-magic-numbers): the block sizes
    app->add_option("--id", o.id, "Source number carried in the payload (default: the port)")
        ->group(identity)
        ->check(CLI::NonNegativeNumber);
    app->add_option(
           "--dest",
           r.dests,
           "Destination addr:port[@weight]; repeatable, messages are spread by weight. Without it the peer only receives")
        ->group("Destinations")
        ->expected(1)
        ->multi_option_policy(CLI::MultiOptionPolicy::TakeAll)
        ->check(syntax("ADDR:PORT[@WEIGHT]", [](const std::string& s) { parse_destination(s); }));

    const char* load = "Load";
    app->add_option("--profile",
                    o.profile,
                    "iops: 64 B messages, closed loop with 4096 outstanding, 100 ms statistics; bulk: 1 MiB messages, 4 "
                    "outstanding, 1 s statistics")
        ->group(load)
        ->capture_default_str()
        ->check(CLI::IsMember({ "iops", "bulk" }));
    app->add_option("--size", o.size_text, "N | a,b,c | min-max | a:w1,b:w2 (B, KiB, MiB, GiB)")
        ->group(load)
        ->check(syntax("SPEC", [](const std::string& s) { size_spec::parse(s); }));
    app->add_option(
           "--answer-size",
           o.answer_size_text,
           "Size of the answers this peer gives to requests (pattern reqresp), same syntax as --size; default: the size of "
           "the request")
        ->group(load)
        ->check(syntax("SPEC", [](const std::string& s) { size_spec::parse(s); }));
    app->add_option("--rate", o.rate_text, "Nmsg/s | Nbps | max | N% (of --reference); k, M, G allowed (decimal)")
        ->group(load)
        ->check(syntax("RATE", [](const std::string& s) { rate_spec::parse(s); }));
    app->add_option("--reference", o.reference_text, "The rate N% refers to")
        ->group(load)
        ->check(syntax("RATE", [](const std::string& s) { rate_spec::parse(s); }));
    app->add_option("--duration", o.duration_ns, "Generate for this long (default 10s for a sender when no --count)")
        ->group(load)
        ->transform(duration);
    app->add_option("--warmup", o.warmup_ns, "Leave out the first part of the generation from the rates")
        ->group(load)
        ->transform(duration);
    app->add_option("--count", o.count, "Stop after N messages")->group(load)->check(CLI::NonNegativeNumber);
    app->add_option("--outstanding", o.outstanding, "Messages in flight at most (closed loop when --rate is max)")
        ->group(load)
        ->check(CLI::PositiveNumber);
    app->add_option("--pattern", r.pattern, "Traffic pattern")
        ->group(load)
        ->capture_default_str()
        ->check(CLI::IsMember({ "uni", "bi", "reqresp" }));

    const char* verification = "Verification";
    app->add_flag(
           "--verify,!--no-verify", o.verify, "Payload check on receipt (default on); --verify=off or --no-verify turns it off")
        ->group(verification);
    app->add_option(
           "--expect-sources", o.expect_sources, "A receiver finishes once N sources announced their end and all arrived")
        ->group(verification)
        ->check(CLI::NonNegativeNumber);
    app->add_option(
           "--drain-timeout", o.drain_timeout_ns, "Longest wait for outstanding messages after the load stopped (default 30s)")
        ->group(verification)
        ->transform(duration);
    app->add_option("--linger", o.linger_ns, "Time a finished peer keeps answering before it stops (default 500ms)")
        ->group(verification)
        ->transform(duration);

    const char* cpu = "CPU";
    app->add_option("--cpu-sender", o.cpu_sender, "Pin the library sender thread")->group(cpu);
    app->add_option("--cpu-receiver", o.cpu_receiver, "Pin the library receiver thread")->group(cpu);
    app->add_option("--cpu-app", r.cpu_app, "Pin the application threads (e.g. 2 or 2,3 or 2-3)")
        ->group(cpu)
        ->check(syntax("LIST", [](const std::string& s) { parse_cpu_list(s); }));

    const char* reporting = "Reporting";
    app->add_option("--log-level", o.log_level, "Library log level (default: the library's)")->group(reporting);
    app->add_option(
           "--stats-interval", o.stats_interval_ns, "Interval of the statistics samples (at least 1ms; default: the profile's)")
        ->group(reporting)
        ->transform(duration)
        ->check(CLI::Range(ns_per_ms, std::numeric_limits<int64_t>::max()));
    app->add_option("--csv", o.csv_path, "Statistics time series")->group(reporting);
    app->add_option("--json", o.json_path, "Summary of the run (JSON)")->group(reporting);
    app->add_option("--summary-csv", o.summary_csv_path, "Summary of the run, one CSV row")->group(reporting);
    app->add_flag("--quiet", o.quiet, "No progress output")->group(reporting);

    const char* verdicts = "Verdicts";
    app->add_option("--verdicts", o.verdicts_path, "Verdicts of the run and the evidence they rest on (JSON)")->group(verdicts);
    app->add_option(
           "--evaluate",
           o.evaluate_path,
           "Read a verdict document, evaluate its evidence again, print the verdicts; exit 1 when the run is not eligible")
        ->group(verdicts);
    app->add_option(
           "--rss-slack", o.rss_slack, "Slack of the memory verdict (SIZE; default 16MiB plus four of the largest messages)")
        ->group(verdicts)
        ->transform(bytes);
    app->add_option(
           "--rss-limit", o.rss_limit, "Hard limit of the resident memory (SIZE; default: derived from the library limits)")
        ->group(verdicts)
        ->transform(bytes);
    app->add_option("--clock-step-limit",
                    o.clock_step_limit_ns,
                    "Largest step of the real-time clock against the monotonic one between two samples (default 50ms)")
        ->group(verdicts)
        ->transform(duration);

    const char* faults = "Faults (seeded filter on what this peer sends)";
    app->add_option("--drop-rate", o.drop_rate, "Probability 0..1")->group(faults)->check(prob);
    app->add_option("--dup-rate", o.dup_rate, "Probability 0..1")->group(faults)->check(prob);
    app->add_option("--reorder-rate", o.reorder_rate, "Probability 0..1")->group(faults)->check(prob);
    app->add_option("--corrupt-rate", o.corrupt_rate, "Probability 0..1")->group(faults)->check(prob);
    app->add_option("--corrupt-min-size", o.corrupt_min_size, "Smallest datagram that may be corrupted")->group(faults);
    app->add_option("--script",
                    r.script,
                    "Scripted fault on the data datagrams this peer sends (repeatable): ACTION@FIRST[xCOUNT][/PERIOD][+DELAY], "
                    "ACTION drop, dup or delay: drop@3, drop@4x3, drop@5/5, dup@3/3, delay@2/4+100ms")
        ->group(faults)
        ->multi_option_policy(CLI::MultiOptionPolicy::TakeAll);
    app->add_option("--outage", o.outage_ns, "Drop everything this peer sends for this long from its first data datagram")
        ->group(faults)
        ->transform(duration);
    app->add_option("--seed", o.seed, "Seed of the message sizes and of the fault filter")->group(faults);
    return app;
}

} // namespace

std::string usage()
{
    options o;
    raw_args r;
    return make_app(o, r)->help();
}

// NOLINTNEXTLINE(modernize-avoid-c-arrays): argv as main() receives it
options parse_options(int argc, const char* const argv[], bool& help)
{
    options o;
    raw_args r;
    help = false;
    auto app = make_app(o, r);
    try {
        app->parse(argc, argv);
    } catch (const CLI::CallForHelp&) {
        help = true;
        return o;
    } catch (const CLI::ParseError& e) {
        std::string what = e.what();
        const std::string prefix = "mdp_peer: ";
        if (what.starts_with(prefix)) {
            what = what.substr(prefix.size());
        }
        fail(what);
    }
    if (!r.listen.empty()) {
        parse_listen(r.listen, o);
    }
    for (const auto& text : r.script) {
        o.script.push_back(parse_fault_rule(text));
    }
    for (const auto& d : r.dests) {
        o.dests.push_back(parse_destination(d));
    }
    o.pat = pattern_of(r.pattern);
    if (!r.cpu_app.empty()) {
        o.cpu_app = parse_cpu_list(r.cpu_app);
    }
    return o;
}

} // namespace peer
