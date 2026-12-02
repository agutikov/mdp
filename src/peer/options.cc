#include "options.h"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <map>
#include <sstream>
#include <stdexcept>

namespace peer {

namespace {

[[noreturn]] void fail(const std::string& what)
{
    throw std::invalid_argument(what);
}

std::string lower(std::string s)
{
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return std::tolower(c); });
    return s;
}

// A number at the start of `text`; `used` is the length of it.
double leading_number(const std::string& text, size_t& used, const std::string& what)
{
    if (text.empty() || !(std::isdigit(static_cast<unsigned char>(text[0])) || text[0] == '.')) {
        fail("expected a number in " + what + " '" + text + "'");
    }
    char* end = nullptr;
    double v = std::strtod(text.c_str(), &end);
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
    long long v = std::strtoll(text.c_str(), &end, 10);
    if (text.empty() || *end != 0 || errno != 0) {
        fail("expected an integer for " + what + ", got '" + text + "'");
    }
    return v;
}

double parse_double(const std::string& text, const std::string& what)
{
    char* end = nullptr;
    double v = std::strtod(text.c_str(), &end);
    if (text.empty() || *end != 0 || !(v >= 0)) {
        fail("expected a non-negative number for " + what + ", got '" + text + "'");
    }
    return v;
}

double parse_probability(const std::string& text, const std::string& what)
{
    double v = parse_double(text, what);
    if (v > 1) {
        fail(what + " is a probability between 0 and 1");
    }
    return v;
}

} // namespace

uint64_t parse_bytes(const std::string& text)
{
    size_t used = 0;
    double v = leading_number(text, used, "size");
    std::string suffix = lower(text.substr(used));
    double mult = 1;
    if (suffix.empty() || suffix == "b") {
        mult = 1;
    } else if (suffix == "k" || suffix == "kib") {
        mult = 1024.0;
    } else if (suffix == "m" || suffix == "mib") {
        mult = 1024.0 * 1024;
    } else if (suffix == "g" || suffix == "gib") {
        mult = 1024.0 * 1024 * 1024;
    } else {
        fail("unknown size suffix in '" + text + "' (B, KiB, MiB, GiB)");
    }
    double bytes = v * mult;
    if (bytes < 1 || bytes > 4294967295.0) {
        fail("size '" + text + "' out of range (1 B .. 4 GiB - 1)");
    }
    return static_cast<uint64_t>(bytes);
}

int64_t parse_duration_ns(const std::string& text)
{
    size_t used = 0;
    double v = leading_number(text, used, "duration");
    std::string suffix = lower(text.substr(used));
    double ns = 1e9;
    if (suffix.empty() || suffix == "s") {
        ns = 1e9;
    } else if (suffix == "ms") {
        ns = 1e6;
    } else if (suffix == "us") {
        ns = 1e3;
    } else if (suffix == "m") {
        ns = 60e9;
    } else {
        fail("unknown duration suffix in '" + text + "' (us, ms, s, m)");
    }
    return static_cast<int64_t>(v * ns);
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
    bool weighted = text.find(':') != std::string::npos;
    if (!weighted && parts.size() == 1 && parts[0].find('-') != std::string::npos) {
        auto dash = parts[0].find('-');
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
        auto colon = p.find(':');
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
    double total = 0;
    for (const auto& i : items_) {
        total += i.weight;
    }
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
    uint64_t m = items_[0].size;
    for (const auto& i : items_) {
        m = std::min(m, i.size);
    }
    return m;
}

uint64_t size_spec::max() const
{
    if (range_) {
        return hi_;
    }
    uint64_t m = 0;
    for (const auto& i : items_) {
        m = std::max(m, i.size);
    }
    return m;
}

double size_spec::mean() const
{
    if (range_) {
        return (static_cast<double>(lo_) + static_cast<double>(hi_)) / 2;
    }
    double total = 0, sum = 0;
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
    std::string t = lower(text);
    if (t == "max" || t.empty()) {
        r.kind = rate_kind::max;
        return r;
    }
    size_t used = 0;
    double v = leading_number(t, used, "rate");
    std::string rest = t.substr(used);
    double mult = 1;
    if (!rest.empty() && (rest[0] == 'k' || rest[0] == 'm' || rest[0] == 'g') && rest != "msg/s") {
        // k, M, G of the decimal system ("m" alone is mega here; "msg/s" starts with m as well)
        if (rest.rfind("msg/s", 0) != 0) {
            mult = rest[0] == 'k' ? 1e3 : rest[0] == 'm' ? 1e6 : 1e9;
            rest = rest.substr(1);
        }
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

double rate_spec::messages_per_second(double mean_size, const rate_spec* reference) const
{
    switch (kind) {
        case rate_kind::max:
            return 0;
        case rate_kind::messages_per_s:
            return value;
        case rate_kind::bits_per_s:
            return value / 8.0 / mean_size;
        case rate_kind::percent:
            if (!reference || reference->kind == rate_kind::max || reference->kind == rate_kind::percent) {
                fail("--rate " + text + " needs --reference with a rate (Nmsg/s or Nbps)");
            }
            return reference->messages_per_second(mean_size, nullptr) * value / 100.0;
    }
    return 0;
}

static destination parse_destination(const std::string& text)
{
    destination d;
    std::string addr = text;
    auto at = text.find('@');
    if (at != std::string::npos) {
        addr = text.substr(0, at);
        d.weight = parse_double(text.substr(at + 1), "destination weight");
        if (!(d.weight > 0)) {
            fail("--dest '" + text + "': the weight must be positive");
        }
    }
    auto colon = addr.rfind(':');
    if (colon == std::string::npos || colon == 0 || colon + 1 == addr.size()) {
        fail("--dest '" + text + "': expected addr:port[@weight]");
    }
    d.host = addr.substr(0, colon);
    d.port = addr.substr(colon + 1);
    return d;
}

static std::vector<int> parse_cpu_list(const std::string& text)
{
    std::vector<int> cpus;
    std::istringstream in(text);
    std::string item;
    while (std::getline(in, item, ',')) {
        auto dash = item.find('-');
        if (dash == std::string::npos) {
            cpus.push_back(static_cast<int>(parse_int(item, "a CPU number")));
        } else {
            int64_t a = parse_int(item.substr(0, dash), "a CPU number"), b = parse_int(item.substr(dash + 1), "a CPU number");
            for (int64_t c = a; c <= b; c++) {
                cpus.push_back(static_cast<int>(c));
            }
        }
    }
    if (cpus.empty()) {
        fail("empty CPU list");
    }
    for (int c : cpus) {
        if (c < 0) {
            fail("CPU numbers are not negative");
        }
    }
    return cpus;
}

std::string usage()
{
    return R"(Usage: mdp_peer [flags]

Identity
  --listen addr:port     local endpoint (default 127.0.0.1:0)
  --config "k=v,..."     library configuration, "key=value" pairs separated by , or ;
  --sockbuf SIZE         kernel send and receive buffer of the socket
  --id N                 source number carried in the payload (default: the port)
Destinations (without --dest the peer only receives)
  --dest addr:port[@weight]   repeatable; messages are spread by weight
Load
  --profile iops|bulk    defaults: iops = 64 B messages, closed loop with 4096 outstanding, 100 ms
                         statistics; bulk = 1 MiB messages, 4 outstanding, 1 s statistics
  --size SPEC            N | a,b,c | min-max | a:w1,b:w2   (B, KiB, MiB, GiB)
  --rate R               Nmsg/s | Nbps | max | N% (of --reference); k, M, G allowed (decimal)
  --reference R          the rate N% refers to
  --duration T           generate for T (500ms, 10s, 2m); default 10s for a sender when no --count
  --warmup T             leave out the first T of the generation from the rates
  --count N              stop after N messages
  --outstanding N        messages in flight at most (closed loop when --rate is max)
  --pattern uni|bi|reqresp
Verification
  --verify[=on|off]      payload check on receipt (default on); --no-verify
  --expect-sources N     a receiver finishes once N sources announced their end and all arrived
  --drain-timeout T      longest wait for outstanding messages after the load stopped (30s)
  --linger T             time a finished peer keeps answering before it stops (500ms)
CPU
  --cpu-sender N, --cpu-receiver N   pin the library threads
  --cpu-app LIST         pin the application threads (e.g. 2 or 2,3 or 2-3)
Reporting
  --log-level L, --stats-interval T, --csv PATH (statistics time series),
  --json PATH (summary), --summary-csv PATH (summary, one row), --quiet
Faults (seeded filter on what this peer sends)
  --drop-rate P, --dup-rate P, --reorder-rate P, --corrupt-rate P, --corrupt-min-size N, --seed N
)";
}

options parse_options(int argc, const char* const argv[], bool& help)
{
    options o;
    help = false;
    std::map<std::string, std::string> given;
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        if (a.rfind("--", 0) != 0) {
            fail("unexpected argument '" + a + "' (flags start with --; see --help)");
        }
        std::string key = a.substr(2), value;
        bool has_value = false;
        auto eq = key.find('=');
        if (eq != std::string::npos) {
            value = key.substr(eq + 1);
            key = key.substr(0, eq);
            has_value = true;
        }
        if (key == "help") {
            help = true;
            return o;
        }
        if (key == "quiet") {
            o.quiet = true;
            continue;
        }
        if (key == "no-verify") {
            o.verify = false;
            continue;
        }
        if (key == "verify") {
            if (!has_value || value == "on") {
                o.verify = true;
            } else if (value == "off") {
                o.verify = false;
            } else {
                fail("--verify takes on or off");
            }
            continue;
        }
        if (!has_value) {
            if (i + 1 >= argc) {
                fail("--" + key + " needs a value");
            }
            value = argv[++i];
        }
        if (key == "listen") {
            o.listen = value;
        } else if (key == "config") {
            o.config_text = value;
        } else if (key == "sockbuf") {
            o.sockbuf = parse_bytes(value);
        } else if (key == "id") {
            o.id = static_cast<uint32_t>(parse_int(value, "--id"));
        } else if (key == "dest") {
            o.dests.push_back(parse_destination(value));
        } else if (key == "profile") {
            if (value != "iops" && value != "bulk") {
                fail("--profile is iops or bulk");
            }
            o.profile = value;
        } else if (key == "size") {
            o.size_text = value;
            size_spec::parse(value);
        } else if (key == "rate") {
            o.rate_text = value;
            rate_spec::parse(value);
        } else if (key == "reference") {
            o.reference_text = value;
            rate_spec::parse(value);
        } else if (key == "duration") {
            o.duration_ns = parse_duration_ns(value);
        } else if (key == "warmup") {
            o.warmup_ns = parse_duration_ns(value);
        } else if (key == "count") {
            o.count = parse_int(value, "--count");
            if (*o.count < 0) {
                fail("--count is not negative");
            }
        } else if (key == "outstanding") {
            o.outstanding = parse_int(value, "--outstanding");
            if (*o.outstanding < 1) {
                fail("--outstanding is at least 1");
            }
        } else if (key == "pattern") {
            if (value == "uni") {
                o.pat = pattern::uni;
            } else if (value == "bi") {
                o.pat = pattern::bi;
            } else if (value == "reqresp") {
                o.pat = pattern::reqresp;
            } else {
                fail("--pattern is uni, bi or reqresp");
            }
        } else if (key == "cpu-sender") {
            o.cpu_sender = static_cast<int>(parse_int(value, "--cpu-sender"));
        } else if (key == "cpu-receiver") {
            o.cpu_receiver = static_cast<int>(parse_int(value, "--cpu-receiver"));
        } else if (key == "cpu-app") {
            o.cpu_app = parse_cpu_list(value);
        } else if (key == "log-level") {
            o.log_level = value;
        } else if (key == "stats-interval") {
            o.stats_interval_ns = parse_duration_ns(value);
            if (o.stats_interval_ns < 1'000'000) {
                fail("--stats-interval is at least 1ms");
            }
        } else if (key == "csv") {
            o.csv_path = value;
        } else if (key == "json") {
            o.json_path = value;
        } else if (key == "summary-csv") {
            o.summary_csv_path = value;
        } else if (key == "drop-rate") {
            o.drop_rate = parse_probability(value, "--drop-rate");
        } else if (key == "dup-rate") {
            o.dup_rate = parse_probability(value, "--dup-rate");
        } else if (key == "reorder-rate") {
            o.reorder_rate = parse_probability(value, "--reorder-rate");
        } else if (key == "corrupt-rate") {
            o.corrupt_rate = parse_probability(value, "--corrupt-rate");
        } else if (key == "corrupt-min-size") {
            o.corrupt_min_size = static_cast<uint64_t>(parse_int(value, "--corrupt-min-size"));
        } else if (key == "seed") {
            o.seed = static_cast<uint64_t>(parse_int(value, "--seed"));
        } else if (key == "drain-timeout") {
            o.drain_timeout_ns = parse_duration_ns(value);
        } else if (key == "linger") {
            o.linger_ns = parse_duration_ns(value);
        } else if (key == "expect-sources") {
            o.expect_sources = static_cast<int>(parse_int(value, "--expect-sources"));
        } else {
            fail("unknown flag --" + key + " (see --help)");
        }
    }
    return o;
}

} // namespace peer
