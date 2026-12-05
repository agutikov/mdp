// The string and dictionary forms of mdp::config.

#include "mdp/config.h"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdlib>
#include <limits>
#include <set>
#include <sstream>
#include <stdexcept>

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
    auto level = spdlog::level::from_str(name);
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
    if (text.empty() || !std::isdigit(static_cast<unsigned char>(text[0]))) {
        bad(key, text, "expected a non-negative integer");
    }
    errno = 0;
    char* end = nullptr;
    unsigned long long v = std::strtoull(text.c_str(), &end, 10); // NOLINT(cppcoreguidelines-avoid-magic-numbers): radix
    if (errno == ERANGE) {
        bad(key, text, "out of range");
    }
    used = static_cast<size_t>(end - text.c_str());
    return v;
}

uint64_t parse_count(const std::string& key, const std::string& text)
{
    size_t used = 0;
    uint64_t v = parse_number(key, text, used);
    if (used != text.size()) {
        bad(key, text, "expected a non-negative integer");
    }
    return v;
}

size_t parse_size(const std::string& key, const std::string& text)
{
    size_t used = 0;
    uint64_t v = parse_number(key, text, used);
    std::string suffix = text.substr(used);
    uint64_t mult = 1;
    // NOLINTBEGIN(cppcoreguidelines-avoid-magic-numbers): the powers of 1024 that the suffixes stand for
    if (suffix == "K") {
        mult = 1ull << 10;
    } else if (suffix == "M") {
        mult = 1ull << 20;
    } else if (suffix == "G") {
        mult = 1ull << 30;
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
    uint64_t v = parse_number(key, text, used);
    std::string unit = text.substr(used);
    uint64_t mult;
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

std::string format_duration(std::chrono::milliseconds d)
{
    int64_t ms = d.count();
    if (ms % ms_per_s == 0) {
        return std::to_string(ms / ms_per_s) + "s";
    }
    return std::to_string(ms) + "ms";
}

endpoint parse_endpoint(const std::string& key, const std::string& text)
{
    size_t colon = text.rfind(':');
    if (colon == std::string::npos) {
        bad(key, text, "expected ip:port");
    }
    std::error_code ec;
    auto addr = asio::ip::make_address_v4(text.substr(0, colon), ec);
    if (ec) {
        bad(key, text, "expected an IPv4 address before the port");
    }
    uint64_t port = parse_count(key, text.substr(colon + 1));
    if (port > std::numeric_limits<uint16_t>::max()) {
        bad(key, text, "port out of range");
    }
    return endpoint(addr, static_cast<uint16_t>(port));
}

int parse_cpu(const std::string& key, const std::string& text)
{
    if (text == "any") {
        return -1;
    }
    uint64_t n = parse_count(key, text);
    if (n > std::numeric_limits<uint16_t>::max()) {
        bad(key, text, "expected a CPU number or 'any'");
    }
    return static_cast<int>(n);
}

// One key: how to set it from text and how to print it.
struct key_entry
{
    const char* name;
    void (*set)(config&, const std::string&);
    std::string (*get)(const config&);
};

#define DURATION_KEY(field)                                                                                                    \
    { #field,                                                                                                                  \
      [](config& c, const std::string& v) { c.field = parse_duration(#field, v); },                                            \
      [](const config& c) { return format_duration(c.field); } }
#define SIZE_KEY(field)                                                                                                        \
    { #field,                                                                                                                  \
      [](config& c, const std::string& v) { c.field = parse_size(#field, v); },                                                \
      [](const config& c) { return std::to_string(c.field); } }

#define CPU_KEY(field)                                                                                                         \
    { #field,                                                                                                                  \
      [](config& c, const std::string& v) { c.field = parse_cpu(#field, v); },                                                 \
      [](const config& c) { return c.field < 0 ? std::string("any") : std::to_string(c.field); } }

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

#define FLAG_KEY(field)                                                                                                        \
    { #field,                                                                                                                  \
      [](config& c, const std::string& v) { c.field = parse_flag(#field, v); },                                                \
      [](const config& c) { return std::string(c.field ? "true" : "false"); } }

const key_entry* keys(size_t& n)
{
    static const key_entry table[] = {
        { "listen",
          [](config& c, const std::string& v) { c.listen = parse_endpoint("listen", v); },
          [](const config& c) { return to_string(c.listen); } },
        { "log_level",
          [](config& c, const std::string& v) {
              try {
                  c.log.level = parse_log_level(v);
              } catch (const std::invalid_argument& e) {
                  bad("log_level", v, e.what());
              }
          },
          [](const config& c) { return std::string(spdlog::level::to_string_view(c.log.level).data()); } },
        DURATION_KEY(peer_start_heartbeat_timeout),
        DURATION_KEY(peer_heartbeat_delay),
        DURATION_KEY(peer_heartbeat_timeout),
        DURATION_KEY(max_confirmation_delay),
        DURATION_KEY(packet_retransmission_timeout),
        { "retransmission_retry_limit",
          [](config& c, const std::string& v) {
              uint64_t n = parse_count("retransmission_retry_limit", v);
              if (n > std::numeric_limits<uint32_t>::max()) {
                  bad("retransmission_retry_limit", v, "out of range");
              }
              c.retransmission_retry_limit = static_cast<uint32_t>(n);
          },
          [](const config& c) { return std::to_string(c.retransmission_retry_limit); } },
        { "delivered_repeats",
          [](config& c, const std::string& v) {
              uint64_t n = parse_count("delivered_repeats", v);
              if (n > std::numeric_limits<uint32_t>::max()) {
                  bad("delivered_repeats", v, "out of range");
              }
              c.delivered_repeats = static_cast<uint32_t>(n);
          },
          [](const config& c) { return std::to_string(c.delivered_repeats); } },
        DURATION_KEY(delivery_timeout),
        { "checksum",
          [](config& c, const std::string& v) {
              if (v == "crc32c") {
                  c.checksum = checksum_mode::crc32c;
              } else if (v == "off") {
                  c.checksum = checksum_mode::off;
              } else {
                  bad("checksum", v, "expected crc32c or off");
              }
          },
          [](const config& c) { return std::string(c.checksum == checksum_mode::crc32c ? "crc32c" : "off"); } },
        SIZE_KEY(block_size),
        SIZE_KEY(max_message_size),
        SIZE_KEY(max_enqueued_messages),
        SIZE_KEY(max_enqueued_packets),
        SIZE_KEY(max_pending_confirmations),
        SIZE_KEY(max_rx_queue),
        SIZE_KEY(max_incomplete_messages),
        SIZE_KEY(max_reassembly_bytes),
        DURATION_KEY(reassembly_timeout),
        SIZE_KEY(max_tracked_messages),
        SIZE_KEY(max_pending_events),
        SIZE_KEY(socket_receive_buffer),
        SIZE_KEY(socket_send_buffer),
        CPU_KEY(receiver_cpu),
        CPU_KEY(sender_cpu),
        FLAG_KEY(latency_histograms),
        SIZE_KEY(message_trace_capacity),
        FLAG_KEY(recovery_histograms),
    };
    n = sizeof(table) / sizeof(table[0]);
    return table;
}

std::string trim(const std::string& s)
{
    size_t b = 0, e = s.size();
    while (b < e && std::isspace(static_cast<unsigned char>(s[b]))) {
        b++;
    }
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) {
        e--;
    }
    return s.substr(b, e - b);
}

} // namespace

config config::from_dict(const std::map<std::string, std::string>& dict)
{
    size_t n = 0;
    const key_entry* table = keys(n);
    config c;
    std::set<std::string> known;
    for (size_t i = 0; i < n; i++) {
        known.insert(table[i].name);
        auto it = dict.find(table[i].name);
        if (it != dict.end()) {
            table[i].set(c, it->second);
        }
    }
    for (const auto& kv : dict) {
        if (!known.count(kv.first)) {
            throw std::invalid_argument("unknown config key '" + kv.first + "'");
        }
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
            size_t eq = item.find('=');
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
    size_t n = 0;
    const key_entry* table = keys(n);
    std::map<std::string, std::string> d;
    for (size_t i = 0; i < n; i++) {
        d[table[i].name] = table[i].get(*this);
    }
    return d;
}

std::string config::to_string() const
{
    size_t n = 0;
    const key_entry* table = keys(n);
    std::string s;
    for (size_t i = 0; i < n; i++) {
        s += std::string(table[i].name) + "=" + table[i].get(*this) + "\n";
    }
    return s;
}

} // namespace mdp
