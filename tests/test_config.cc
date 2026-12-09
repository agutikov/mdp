// config: the string and dictionary forms round-trip, the key list in the
// header is the key list the parser knows, bad input is refused.
#include "check.h"

#include "mdp/context.h"

#include <array>
#include <cstdint>
#include <map>
#include <set>
#include <stdexcept>
#include <string>

template<class F>
static bool throws_invalid(F f)
{
    try {
        f();
    } catch (const std::invalid_argument&) {
        return true;
    }
    return false;
}

static void round_trip()
{
    using namespace std::chrono_literals;
    // Defaults.
    mdp::config d;
    std::string s = d.to_string();
    CHECK_EQ(mdp::config::from_string(s).to_string(), s);
    CHECK(mdp::config::from_dict(d.to_dict()).to_string() == s);

    // Every key set to something else.
    std::string text = "# a comment\n"
                       "listen = 127.0.0.1:4242\n"
                       "log_level=debug\n"
                       "peer_start_heartbeat_timeout=45s\n"
                       "peer_heartbeat_delay=250ms\n"
                       "peer_heartbeat_timeout=7s\n"
                       "max_confirmation_delay=3ms\n"
                       "packet_retransmission_timeout=500ms\n"
                       "retransmission_retry_limit=4\n"
                       "max_message_size=512\n"
                       "block_size=4K\n"
                       "max_incomplete_messages=7\n"
                       "max_reassembly_bytes=2M\n"
                       "reassembly_timeout=3s\n"
                       "max_enqueued_messages=10\n"
                       "max_enqueued_packets=2K\n"
                       "max_tracked_messages=20\n"
                       "max_pending_events=30\n"
                       "socket_receive_buffer=4M\n"
                       "socket_send_buffer=1G\n"
                       "receive_slots=2K\n"
                       "send_slots=3\n"
                       "max_data_datagrams_per_peer=5\n"
                       "block_share_percent=75\n"
                       "max_confirmation_datagrams_per_peer=6\n"
                       "max_closing_datagrams_per_peer=7\n"
                       "max_rx_held_datagrams=8\n"
                       "max_backoff_doublings=9\n";
    mdp::config c = mdp::config::from_string(text);
    CHECK_EQ(mdp::to_string(c.listen), std::string("127.0.0.1:4242"));
    CHECK(c.log.level == spdlog::level::debug);
    CHECK(c.peer_start_heartbeat_timeout == 45s);
    CHECK(c.peer_heartbeat_delay == 250ms);
    CHECK(c.peer_heartbeat_timeout == 7s);
    CHECK(c.max_confirmation_delay == 3ms);
    CHECK(c.packet_retransmission_timeout == 500ms);
    CHECK_EQ(c.retransmission_retry_limit, 4u);
    CHECK_EQ(c.max_message_size, 512u);
    CHECK_EQ(c.block_size, 4096u);
    CHECK_EQ(c.max_incomplete_messages, 7u);
    CHECK_EQ(c.max_reassembly_bytes, size_t(2) << 20);
    CHECK(c.reassembly_timeout == 3s);
    CHECK_EQ(c.max_enqueued_messages, 10u);
    CHECK_EQ(c.max_enqueued_packets, 2048u);
    CHECK_EQ(c.max_tracked_messages, 20u);
    CHECK_EQ(c.max_pending_events, 30u);
    CHECK_EQ(c.socket_receive_buffer, size_t(4) << 20);
    CHECK_EQ(c.socket_send_buffer, size_t(1) << 30);
    CHECK_EQ(c.receive_slots, 2048u);
    CHECK_EQ(c.send_slots, 3u);
    CHECK_EQ(c.max_data_datagrams_per_peer, 5u);
    CHECK_EQ(c.block_share_percent, 75u);
    CHECK_EQ(c.max_confirmation_datagrams_per_peer, 6u);
    CHECK_EQ(c.max_closing_datagrams_per_peer, 7u);
    CHECK_EQ(c.max_rx_held_datagrams, 8u);
    CHECK_EQ(c.max_backoff_doublings, 9u);

    std::string out = c.to_string();
    CHECK_EQ(mdp::config::from_string(out).to_string(), out);
    CHECK_EQ(mdp::config::from_dict(c.to_dict()).to_string(), out);
    // The text is stable: parsing it again changes no value.
    CHECK(mdp::config::from_string(out).peer_heartbeat_delay == 250ms);
}

static void key_list_is_the_parsers()
{
    std::map<std::string, std::string> defaults;
    std::set<std::string> macro_keys;
#define X(name, kind, def, status, desc)                                                                                       \
    macro_keys.insert(#name);                                                                                                  \
    defaults[#name] = def;
    MDP_CONFIG_KEYS(X)
#undef X
    auto dict = mdp::config().to_dict();
    std::set<std::string> parser_keys;
    for (const auto& kv : dict) {
        parser_keys.insert(kv.first);
    }
    CHECK(macro_keys == parser_keys);
    // The documented defaults are the defaults of the struct.
    CHECK(defaults == dict);
}

static void refused()
{
    using namespace std::chrono_literals;
    CHECK(throws_invalid([] { mdp::config::from_string("no_such_key=1"); }));
    CHECK(throws_invalid([] { mdp::config::from_string("max_message_size"); }));
    CHECK(throws_invalid([] { mdp::config::from_string("max_message_size=1\nmax_message_size=2"); }));
    CHECK(throws_invalid([] { mdp::config::from_string("max_message_size=-1"); }));
    CHECK(throws_invalid([] { mdp::config::from_string("max_message_size=12X"); }));
    CHECK(throws_invalid([] { mdp::config::from_string("max_message_size=99999999999999999999"); }));
    CHECK(throws_invalid([] { mdp::config::from_string("peer_heartbeat_delay=100"); }));
    CHECK(throws_invalid([] { mdp::config::from_string("peer_heartbeat_delay=1h"); }));
    CHECK(throws_invalid([] { mdp::config::from_string("log_level=loud"); }));
    CHECK(throws_invalid([] { mdp::config::from_string("checksum=crc32"); }));
    CHECK(mdp::config().checksum == mdp::checksum_mode::off);
    CHECK(mdp::config::from_string("checksum=crc32c").checksum == mdp::checksum_mode::crc32c);
    CHECK(throws_invalid([] { mdp::config::from_string("listen=127.0.0.1"); }));
    CHECK(throws_invalid([] { mdp::config::from_string("listen=127.0.0.1:70000"); }));
    CHECK(throws_invalid([] { mdp::config::from_string("listen=[::1]:5000"); }));
    CHECK(throws_invalid([] { mdp::config::from_dict({ { "bogus", "1" } }); }));
    CHECK(throws_invalid([] { mdp::config::from_dict({ { "retransmission_retry_limit", "4294967296" } }); }));

    // Values the context cannot honour.
    auto refused_by_context = [](auto change) {
        return throws_invalid([&] {
            mdp::config c;
            c.listen = mdp::resolve("127.0.0.1", "0");
            change(c);
            mdp::context ctx(c);
        });
    };
    // block sizes: 1K, 4K, 8K only
    for (size_t bad : { size_t(0), size_t(512), size_t(1500), size_t(2048), size_t(1025), size_t(16384), size_t(65536) }) {
        CHECK(refused_by_context([&](mdp::config& c) { c.block_size = bad; }));
    }
    for (size_t good : { size_t(1024), size_t(4096), size_t(8192) }) {
        CHECK(!refused_by_context([&](mdp::config& c) { c.block_size = good; }));
        // the largest message is exactly what the bitmap allows, one more is refused
        CHECK(!refused_by_context([&](mdp::config& c) {
            c.block_size = good;
            c.max_message_size = mdp::max_message_size_for(good);
        }));
        CHECK(refused_by_context([&](mdp::config& c) {
            c.block_size = good;
            c.max_message_size = mdp::max_message_size_for(good) + 1;
        }));
    }
    // a limit that is fine for 8K is too large for 1K
    CHECK(refused_by_context([](mdp::config& c) { c.max_message_size = size_t(64) << 20; }));
    CHECK(!refused_by_context([](mdp::config& c) {
        c.block_size = 8192;
        c.max_message_size = size_t(64) << 20;
    }));
    CHECK(refused_by_context([](mdp::config& c) { c.max_message_size = size_t(1) << 32; }));
    CHECK(!refused_by_context([](mdp::config& c) { c.max_message_size = 1; }));
    CHECK(refused_by_context([](mdp::config& c) { c.max_incomplete_messages = 0; }));
    CHECK(refused_by_context([](mdp::config& c) {
        c.max_message_size = 1 << 20;
        c.max_reassembly_bytes = (1 << 20) - 1;
    }));
    CHECK(refused_by_context(
        [](mdp::config& c) { c.max_reassembly_bytes = mdp::max_message_size_for(1024) - 1; })); // 0 is the default only
    CHECK(refused_by_context([](mdp::config& c) { c.reassembly_timeout = 0ms; }));
    // the removed keys are unknown
    CHECK(throws_invalid([] { mdp::config::from_string("max_packet_size=1472"); }));
    CHECK(throws_invalid([] { mdp::config::from_string("min_packet_size=64"); }));
    CHECK(throws_invalid([] {
        mdp::config c;
        c.listen = mdp::endpoint(asio::ip::make_address("::1"), 0);
        mdp::context ctx(c);
    }));
}

// 0 (the default) means the most the block size allows, and four times that for reassembly.
static void derived_defaults()
{
    mdp::config c;
    CHECK_EQ(c.max_message_size, 0u);
    CHECK_EQ(c.max_reassembly_bytes, 0u);
    CHECK_EQ(c.message_size_limit(), size_t(8) * 1000 * 1024);
    CHECK_EQ(c.reassembly_limit(), 4 * c.message_size_limit());
    c.block_size = 4096;
    CHECK_EQ(c.message_size_limit(), size_t(8) * 4072 * 4096);
    c.block_size = 8192;
    CHECK_EQ(c.message_size_limit(), size_t(8) * 8168 * 8192);
    c.max_message_size = 1000;
    CHECK_EQ(c.message_size_limit(), 1000u);
    CHECK_EQ(c.reassembly_limit(), 4000u);
    c.max_reassembly_bytes = 5000;
    CHECK_EQ(c.reassembly_limit(), 5000u);
}

// The keys that size an instance or bound what it does in one round: the defaults, the ends of their ranges, which
// the context accepts, and the text of the refusal of what is outside them.
struct size_key
{
    const char* name;
    const char* value; // the default
    uint64_t least;
    uint64_t most;
};

static constexpr std::array size_keys{
    size_key{ "receive_slots", "1024", 1, 65536 },
    size_key{ "send_slots", "2048", 1, 65536 },
    size_key{ "max_data_datagrams_per_peer", "62", 1, 65536 },
    size_key{ "block_share_percent", "50", 1, 100 },
    size_key{ "max_confirmation_datagrams_per_peer", "32", 1, 65536 },
    size_key{ "max_closing_datagrams_per_peer", "4", 1, 65536 },
    size_key{ "max_rx_held_datagrams", "100000", 1, 16777216 },
    size_key{ "max_backoff_doublings", "6", 0, 16 },
    size_key{ "max_peers", "64", 1, 65536 },
};

// The text of the exception a context refuses a configuration with; empty: accepted.
static std::string refusal(const std::string& key, uint64_t value)
{
    mdp::config c = mdp::config::from_string(key + "=" + std::to_string(value));
    c.listen = mdp::resolve("127.0.0.1", "0");
    try {
        mdp::context ctx(c);
    } catch (const std::invalid_argument& e) {
        return e.what();
    }
    return {};
}

static void sizes()
{
    const auto defaults = mdp::config().to_dict();
    for (const auto& k : size_keys) {
        const std::string name = k.name;
        CHECK_EQ(defaults.at(name), std::string(k.value));
        const std::string text =
            "mdp::config::" + name + ": must be " + std::to_string(k.least) + " to " + std::to_string(k.most);
        CHECK_EQ(refusal(name, k.least), std::string());
        // The largest value is accepted when the memory limit holds what it asks for, and refused naming the sizes when
        // not (the plan, tests/test_memory_plan.cc).
        const std::string most = refusal(name, k.most);
        if (!most.empty()) {
            std::printf("%s=%llu: %s\n", name.c_str(), static_cast<unsigned long long>(k.most), most.c_str());
            CHECK(most.find("memory_limit") != std::string::npos);
        }
        CHECK_EQ(refusal(name, k.most + 1), text);
        if (k.least > 0) {
            CHECK_EQ(refusal(name, k.least - 1), text);
        }
        CHECK(throws_invalid([&] { mdp::config::from_string(name + "=-1"); }));
        std::string why;
        try {
            mdp::config::from_string(name + "=many");
        } catch (const std::invalid_argument& e) {
            why = e.what();
        }
        CHECK_EQ(why, "config key '" + name + "' = 'many': expected a non-negative integer");
    }
}

int main()
{
    derived_defaults();
    round_trip();
    key_list_is_the_parsers();
    refused();
    sizes();
    return CHECK_RESULT();
}
