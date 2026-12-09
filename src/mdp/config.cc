// The string and dictionary forms of mdp::config.

#include "mdp/config.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <map>
#include <set>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>

namespace mdp {

bool trace_compiled()
{
#ifdef MDP_TRACE
    return true;
#else
    return false;
#endif
}

spdlog::level::level_enum parse_log_level(const std::string& name)
{
    const auto level = spdlog::level::from_str(name);
    // from_str() answers "off" for a name it does not know.
    if (level == spdlog::level::off && name != "off") {
        throw std::invalid_argument("unknown log level '" + name + "' (off|critical|error|warn|info|debug|trace)");
    }
    return level;
}

namespace {

[[noreturn]] void bad(const std::string& key, const std::string& value, const std::string& why)
{
    throw std::invalid_argument("config key '" + key + "' = '" + value + "': " + why);
}

constexpr int64_t ms_per_s = 1000;

uint64_t parse_number(const std::string& key, const std::string& text, size_t& used)
{
    if (text.empty() || (std::isdigit(static_cast<unsigned char>(text[0])) == 0)) {
        bad(key, text, "expected a non-negative integer");
    }
    errno = 0;
    char* end = nullptr;
    const unsigned long long v = std::strtoull(text.c_str(), &end, 10); // NOLINT(cppcoreguidelines-avoid-magic-numbers): radix
    if (errno == ERANGE) {
        bad(key, text, "out of range");
    }
    used = static_cast<size_t>(end - text.c_str());
    return v;
}

uint64_t parse_count(const std::string& key, const std::string& text)
{
    size_t used = 0;
    const uint64_t v = parse_number(key, text, used);
    if (used != text.size()) {
        bad(key, text, "expected a non-negative integer");
    }
    return v;
}

size_t parse_size(const std::string& key, const std::string& text)
{
    size_t used = 0;
    const uint64_t v = parse_number(key, text, used);
    const std::string suffix = text.substr(used);
    uint64_t mult = 1;
    // NOLINTBEGIN(cppcoreguidelines-avoid-magic-numbers): the powers of 1024 that the suffixes stand for
    if (suffix == "K") {
        mult = 1ULL << 10U;
    } else if (suffix == "M") {
        mult = 1ULL << 20U;
    } else if (suffix == "G") {
        mult = 1ULL << 30U;
    } else if (!suffix.empty()) {
        bad(key, text, "expected bytes with an optional K, M or G suffix");
    }
    // NOLINTEND(cppcoreguidelines-avoid-magic-numbers)
    if (v > std::numeric_limits<uint64_t>::max() / mult) {
        bad(key, text, "out of range");
    }
    return static_cast<size_t>(v * mult);
}

std::chrono::milliseconds parse_duration(const std::string& key, const std::string& text)
{
    size_t used = 0;
    const uint64_t v = parse_number(key, text, used);
    const std::string unit = text.substr(used);
    uint64_t mult = 0;
    if (unit == "ms") {
        mult = 1;
    } else if (unit == "s") {
        mult = ms_per_s;
    } else {
        bad(key, text, "expected a duration like 100ms or 2s");
    }
    if (v > static_cast<uint64_t>(std::numeric_limits<int64_t>::max() / ms_per_s)) {
        bad(key, text, "out of range");
    }
    return std::chrono::milliseconds(static_cast<int64_t>(v * mult));
}

constexpr int64_t us_per_ms = 1000;

// "<n>us", "<n>ms" or "<n>s".
std::chrono::microseconds parse_short_duration(const std::string& key, const std::string& text)
{
    size_t used = 0;
    const uint64_t v = parse_number(key, text, used);
    const std::string unit = text.substr(used);
    int64_t mult = 0;
    if (unit == "us") {
        mult = 1;
    } else if (unit == "ms") {
        mult = us_per_ms;
    } else if (unit == "s") {
        mult = us_per_ms * ms_per_s;
    } else {
        bad(key, text, "expected a duration like 20us, 100ms or 2s");
    }
    if (std::cmp_greater(v, std::numeric_limits<int64_t>::max() / mult)) {
        bad(key, text, "out of range");
    }
    return std::chrono::microseconds(static_cast<int64_t>(v) * mult);
}

std::string format_duration(std::chrono::milliseconds d)
{
    const int64_t ms = d.count();
    if (ms % ms_per_s == 0) {
        return std::to_string(ms / ms_per_s) + "s";
    }
    return std::to_string(ms) + "ms";
}

std::string format_short_duration(std::chrono::microseconds d)
{
    const int64_t us = d.count();
    if (us % us_per_ms == 0) {
        return format_duration(std::chrono::milliseconds(us / us_per_ms));
    }
    return std::to_string(us) + "us";
}

// The values of a key that names one of a few things, with their names.
template<class E>
struct named
{
    E value{};
    const char* name = nullptr;
};

constexpr std::array receive_clock_names{
    named{ .value = receive_clock_source::datagram, .name = "datagram" },
    named{ .value = receive_clock_source::call, .name = "call" },
};

constexpr std::array engine_idle_names{
    named{ .value = engine_idle_policy::spin_then_sleep, .name = "spin_then_sleep" },
    named{ .value = engine_idle_policy::sleep, .name = "sleep" },
    named{ .value = engine_idle_policy::spin, .name = "spin" },
};

constexpr std::array send_wait_names{
    named{ .value = send_wait_policy::gather_by_rate, .name = "gather_by_rate" },
    named{ .value = send_wait_policy::no_gather, .name = "no_gather" },
    named{ .value = send_wait_policy::gather_after_short_wait, .name = "gather_after_short_wait" },
    named{ .value = send_wait_policy::gather_after_round, .name = "gather_after_round" },
    named{ .value = send_wait_policy::fixed_sleep, .name = "fixed_sleep" },
};

template<class E, size_t N>
E parse_name(const std::string& key, const std::string& text, const std::array<named<E>, N>& names)
{
    const auto found = std::ranges::find_if(names, [&text](const named<E>& n) { return text == n.name; });
    if (found != names.end()) {
        return found->value;
    }
    std::string expected;
    for (const auto& n : names) {
        expected += expected.empty() ? "" : ", ";
        expected += n.name;
    }
    bad(key, text, "expected one of " + expected);
}

template<class E, size_t N>
std::string name_of(E value, const std::array<named<E>, N>& names)
{
    const auto found = std::ranges::find_if(names, [value](const named<E>& n) { return n.value == value; });
    return found != names.end() ? found->name : "?";
}

endpoint parse_endpoint(const std::string& key, const std::string& text)
{
    const size_t colon = text.rfind(':');
    if (colon == std::string::npos) {
        bad(key, text, "expected ip:port");
    }
    std::error_code ec;
    const auto addr = asio::ip::make_address_v4(text.substr(0, colon), ec);
    if (ec) {
        bad(key, text, "expected an IPv4 address before the port");
    }
    const uint64_t port = parse_count(key, text.substr(colon + 1));
    if (port > std::numeric_limits<uint16_t>::max()) {
        bad(key, text, "port out of range");
    }
    return { addr, static_cast<uint16_t>(port) };
}

int parse_cpu(const std::string& key, const std::string& text)
{
    if (text == "any") {
        return -1;
    }
    const uint64_t n = parse_count(key, text);
    if (n > std::numeric_limits<uint16_t>::max()) {
        bad(key, text, "expected a CPU number or 'any'");
    }
    return static_cast<int>(n);
}

// One key: how to set it from text and how to print it.
struct key_entry
{
    const char* name;
    void (*set)(config&, const char* key, const std::string&);
    std::string (*get)(const config&);
};

bool parse_flag(const std::string& key, const std::string& text)
{
    if (text == "true") {
        return true;
    }
    if (text == "false") {
        return false;
    }
    bad(key, text, "expected true or false");
}

// The keys that are read and printed alike, by the type of their member.
template<auto Member>
constexpr key_entry duration_key(const char* name)
{
    return {
        name,
        [](config& c, const char* key, const std::string& v) { c.*Member = parse_duration(key, v); },
        [](const config& c) { return format_duration(c.*Member); },
    };
}

template<auto Member>
constexpr key_entry short_duration_key(const char* name)
{
    return {
        name,
        [](config& c, const char* key, const std::string& v) { c.*Member = parse_short_duration(key, v); },
        [](const config& c) { return format_short_duration(c.*Member); },
    };
}

template<auto Member>
constexpr key_entry size_key(const char* name)
{
    return {
        name,
        [](config& c, const char* key, const std::string& v) { c.*Member = parse_size(key, v); },
        [](const config& c) { return std::to_string(c.*Member); },
    };
}

template<auto Member>
constexpr key_entry count_key(const char* name) // a count of 32 bits
{
    return {
        name,
        [](config& c, const char* key, const std::string& v) {
            const uint64_t count = parse_count(key, v);
            if (count > std::numeric_limits<uint32_t>::max()) {
                bad(key, v, "out of range");
            }
            c.*Member = static_cast<uint32_t>(count);
        },
        [](const config& c) { return std::to_string(c.*Member); },
    };
}

template<auto Member>
constexpr key_entry cpu_key(const char* name)
{
    return {
        name,
        [](config& c, const char* key, const std::string& v) { c.*Member = parse_cpu(key, v); },
        [](const config& c) { return c.*Member < 0 ? std::string("any") : std::to_string(c.*Member); },
    };
}

template<auto Member>
constexpr key_entry flag_key(const char* name)
{
    return {
        name,
        [](config& c, const char* key, const std::string& v) { c.*Member = parse_flag(key, v); },
        [](const config& c) { return std::string(c.*Member ? "true" : "false"); },
    };
}

// The entry of a member of config under the member's name.
// NOLINTBEGIN(cppcoreguidelines-macro-usage,bugprone-macro-parentheses): the field is a name in a qualified name and in
// a string, where neither a function nor parentheses can stand
#define MDP_KEY(kind, field) kind##_key<&config::field>(#field)
// NOLINTEND(cppcoreguidelines-macro-usage,bugprone-macro-parentheses)

std::span<const key_entry> keys()
{
    static const auto table = std::to_array<key_entry>({
        {
            .name = "listen",
            .set = [](config& c, const char* key, const std::string& v) { c.listen = parse_endpoint(key, v); },
            .get = [](const config& c) { return to_string(c.listen); },
        },
        {
            .name = "log_level",
            .set =
                [](config& c, const char* key, const std::string& v) {
                    try {
                        c.log.level = parse_log_level(v);
                    } catch (const std::invalid_argument& e) {
                        bad(key, v, e.what());
                    }
                },
            .get = [](const config& c) { return std::string(spdlog::level::to_string_view(c.log.level).data()); },
        },
        MDP_KEY(duration, peer_start_heartbeat_timeout),
        MDP_KEY(duration, peer_heartbeat_delay),
        MDP_KEY(duration, peer_heartbeat_timeout),
        MDP_KEY(duration, confirmation_repeat_delay),
        MDP_KEY(duration, max_confirmation_delay),
        MDP_KEY(duration, packet_retransmission_timeout),
        MDP_KEY(count, retransmission_retry_limit),
        {
            .name = "checksum",
            .set =
                [](config& c, const char* key, const std::string& v) {
                    if (v == "crc32c") {
                        c.checksum = checksum_mode::crc32c;
                    } else if (v == "off") {
                        c.checksum = checksum_mode::off;
                    } else {
                        bad(key, v, "expected crc32c or off");
                    }
                },
            .get = [](const config& c) { return std::string(c.checksum == checksum_mode::crc32c ? "crc32c" : "off"); },
        },
        MDP_KEY(size, block_size),
        MDP_KEY(size, max_message_size),
        MDP_KEY(size, max_enqueued_messages),
        MDP_KEY(size, max_enqueued_packets),
        MDP_KEY(size, max_pending_confirmations),
        MDP_KEY(size, max_rx_queue),
        MDP_KEY(size, max_incomplete_messages),
        MDP_KEY(size, max_reassembly_bytes),
        MDP_KEY(duration, reassembly_timeout),
        MDP_KEY(size, max_tracked_messages),
        MDP_KEY(size, max_pending_events),
        MDP_KEY(size, memory_limit),
        MDP_KEY(count, max_peers),
        MDP_KEY(size, socket_receive_buffer),
        MDP_KEY(size, socket_send_buffer),
        MDP_KEY(cpu, engine_cpu),
        {
            .name = "engine_idle",
            .set =
                [](config& c, const char* key, const std::string& v) { c.engine_idle = parse_name(key, v, engine_idle_names); },
            .get = [](const config& c) { return name_of(c.engine_idle, engine_idle_names); },
        },
        MDP_KEY(short_duration, engine_spin),
        MDP_KEY(flag, latency_histograms),
        MDP_KEY(size, message_trace_capacity),
        MDP_KEY(flag, recovery_histograms),
        MDP_KEY(size, receive_slots),
        MDP_KEY(size, send_slots),
        MDP_KEY(size, max_data_datagrams_per_peer),
        MDP_KEY(size, block_share_percent),
        {
            .name = "receive_clock",
            .set = [](config& c,
                      const char* key,
                      const std::string& v) { c.receive_clock = parse_name(key, v, receive_clock_names); },
            .get = [](const config& c) { return name_of(c.receive_clock, receive_clock_names); },
        },
        MDP_KEY(flag, peer_traffic_counters),
        {
            .name = "send_wait",
            .set = [](config& c, const char* key, const std::string& v) { c.send_wait = parse_name(key, v, send_wait_names); },
            .get = [](const config& c) { return name_of(c.send_wait, send_wait_names); },
        },
        MDP_KEY(short_duration, send_wait_pause),
        MDP_KEY(short_duration, send_wait_interval),
        MDP_KEY(size, send_wait_min_datagrams),
        MDP_KEY(flag, send_from_payload),
        MDP_KEY(flag, send_segmentation),
        MDP_KEY(size, send_segmentation_max_message),
        MDP_KEY(short_duration, receive_gather_pause),
        MDP_KEY(flag, receive_coalescing),
        MDP_KEY(size, max_confirmation_datagrams_per_peer),
        MDP_KEY(size, max_closing_datagrams_per_peer),
        MDP_KEY(size, max_rx_held_datagrams),
        MDP_KEY(count, max_backoff_doublings),
        MDP_KEY(size, max_datagrams_in_flight),
        MDP_KEY(size, watermark_announce_ids),
        MDP_KEY(size, early_retransmission_distance),
        MDP_KEY(size, confirmation_hold_percent),
        MDP_KEY(size, blocks_per_progress_report),
    });
    return table;
}
#undef MDP_KEY

std::string trim(const std::string& s)
{
    size_t b = 0;
    size_t e = s.size();
    while (b < e && (std::isspace(static_cast<unsigned char>(s[b])) != 0)) {
        b++;
    }
    while (e > b && (std::isspace(static_cast<unsigned char>(s[e - 1])) != 0)) {
        e--;
    }
    return s.substr(b, e - b);
}

} // namespace

config config::from_dict(const std::map<std::string, std::string>& dict)
{
    config c;
    std::set<std::string> known;
    for (const key_entry& k : keys()) {
        known.insert(k.name);
        const auto it = dict.find(k.name);
        if (it != dict.end()) {
            k.set(c, k.name, it->second);
        }
    }
    const auto unknown = std::ranges::find_if(dict, [&known](const auto& kv) { return !known.contains(kv.first); });
    if (unknown != dict.end()) {
        throw std::invalid_argument("unknown config key '" + unknown->first + "'");
    }
    return c;
}

config config::from_string(const std::string& text)
{
    std::map<std::string, std::string> dict;
    std::string line;
    std::istringstream in(text);
    while (std::getline(in, line)) {
        std::istringstream parts(line);
        std::string item;
        while (std::getline(parts, item, ';')) {
            item = trim(item);
            if (item.empty() || item[0] == '#') {
                if (!item.empty()) {
                    break; // a comment runs to the end of the line
                }
                continue;
            }
            const size_t eq = item.find('=');
            if (eq == std::string::npos) {
                throw std::invalid_argument("config: expected key=value, got '" + item + "'");
            }
            std::string key = trim(item.substr(0, eq));
            if (!dict.emplace(key, trim(item.substr(eq + 1))).second) {
                throw std::invalid_argument("config: key '" + key + "' given twice");
            }
        }
    }
    return from_dict(dict);
}

std::map<std::string, std::string> config::to_dict() const
{
    std::map<std::string, std::string> d;
    for (const key_entry& k : keys()) {
        d[k.name] = k.get(*this);
    }
    return d;
}

std::string config::to_string() const
{
    std::string s;
    for (const key_entry& k : keys()) {
        s += std::string(k.name) + "=" + k.get(*this) + "\n";
    }
    return s;
}

} // namespace mdp
