#pragma once

// Command line of mdp_peer: parsing of the flags and of the size, rate,
// duration and destination syntaxes.

#include "mdp/filter.h"

#include <cstdint>
#include <optional>
#include <random>
#include <string>
#include <vector>

namespace peer {

// "64", "1KiB", "4MiB", "2GiB", also K/M/G; a bare number is bytes (CLI11 size syntax, whole numbers).
uint64_t parse_bytes(const std::string& text);
// "500ms", "10s", "2m", a bare number is seconds. Returns nanoseconds.
int64_t parse_duration_ns(const std::string& text);

struct size_item
{
    uint64_t size = 0;
    double weight = 1;
};

// A scripted fault: "drop@3" (the 3rd data datagram), "drop@4x3" (3 from the 4th), "drop@5/5" (every 5th), "dup@3/3"
// (a copy of every 3rd), "delay@2/4+100ms" (every 4th from the 2nd held back 100 ms). ACTION@FIRST[xCOUNT][/PERIOD][+DELAY];
// see mdp::fault_rule. Throws std::invalid_argument.
mdp::fault_rule parse_fault_rule(const std::string& text);

// The sizes of the messages: fixed, a list (equal weights), a uniform range
// min-max or a weighted mix a:w1,b:w2.
class size_spec
{
public:
    static size_spec parse(const std::string& text);

    uint64_t sample(std::mt19937_64& rng) const;
    [[nodiscard]] uint64_t min() const;
    [[nodiscard]] uint64_t max() const;
    [[nodiscard]] double mean() const;
    [[nodiscard]] const std::string& text() const { return text_; }

private:
    std::string text_;
    std::vector<size_item> items_;
    bool range_ = false;
    uint64_t lo_ = 0, hi_ = 0;
};

enum class rate_kind : uint8_t
{
    max,
    messages_per_s,
    bits_per_s,
    percent,
};

struct rate_spec
{
    rate_kind kind = rate_kind::max;
    double value = 0;
    std::string text = "max";

    static rate_spec parse(const std::string& text);
    // Messages per second for messages of `mean_size` bytes; `reference` is the
    // rate a percentage refers to (not a percentage itself). 0: unpaced.
    double messages_per_second(double mean_size, const rate_spec* reference) const;
};

struct destination
{
    std::string host;
    std::string port;
    double weight = 1;
};

enum class pattern : uint8_t
{
    uni,
    bi,
    reqresp,
};

struct options
{
    // NOLINTBEGIN(cppcoreguidelines-avoid-magic-numbers): the default of the flag, shown by --help
    std::string listen_host = "0.0.0.0";
    std::optional<int> listen_port; // none: the first free port from port_base
    int port_base = 9000;
    int port_tries = 100;
    std::string config_text;
    std::optional<uint64_t> sockbuf;
    std::optional<size_t> block_size;
    std::vector<destination> dests;

    std::string profile = "iops";
    std::string size_text;        // empty: the profile's
    std::string answer_size_text; // empty: an answer is as large as its request (pattern reqresp, the responder)
    std::string rate_text;        // empty: max
    std::string reference_text;   // what "N%" refers to
    std::optional<int64_t> duration_ns;
    int64_t warmup_ns = 0;
    std::optional<int64_t> count;
    std::optional<int64_t> outstanding;
    pattern pat = pattern::uni;
    bool verify = true;

    int cpu_sender = -1;
    int cpu_receiver = -1;
    std::vector<int> cpu_app;

    std::string log_level;         // empty: the library default
    int64_t stats_interval_ns = 0; // 0: the profile's
    std::string csv_path, json_path, summary_csv_path;
    bool quiet = false;

    double drop_rate = 0, dup_rate = 0, reorder_rate = 0, corrupt_rate = 0;
    uint64_t corrupt_min_size = 0;
    uint64_t seed = 1;
    std::vector<mdp::fault_rule> script; // --script, in the order given
    int64_t outage_ns = 0;               // --outage

    int64_t drain_timeout_ns = 30'000'000'000;
    int64_t linger_ns = 500'000'000;
    int expect_sources = 0;
    std::optional<uint32_t> id;

    // Verdicts (verdicts.h): the file the verdict document is written to, the limits of the memory and clock
    // verdicts, and --evaluate, which reads a verdict document, evaluates its evidence again and exits.
    std::string verdicts_path;
    std::string evaluate_path;
    std::optional<uint64_t> rss_slack; // bytes; default 16 MiB plus 4 largest messages
    uint64_t rss_limit = 0;            // bytes; 0: derived from the configured limits
    int64_t clock_step_limit_ns = 50'000'000;
    // NOLINTEND(cppcoreguidelines-avoid-magic-numbers)
};

// Throws std::invalid_argument with a message for the user. Sets `help` when
// --help was given.
// NOLINTNEXTLINE(modernize-avoid-c-arrays): argv as main() receives it
options parse_options(int argc, const char* const argv[], bool& help);
std::string usage();

} // namespace peer
