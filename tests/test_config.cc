// config: the string and dictionary forms round-trip, the key list in the
// header is the key list the parser knows, bad input is refused.
#include "check.h"

#include "mdp/context.h"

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
                       "log_level=debug; log_file=/tmp/mdp.log\n"
                       "peer_start_heartbeat_timeout=45s\n"
                       "peer_heartbeat_delay=250ms\n"
                       "peer_heartbeat_timeout=7s\n"
                       "max_confirmation_delay=3ms\n"
                       "packet_retransmission_timeout=500ms\n"
                       "retransmission_retry_limit=4\n"
                       "max_message_size=512\n"
                       "min_packet_size=128\n"
                       "max_packet_size=1K\n"
                       "max_enqueued_messages=10\n"
                       "max_enqueued_packets=2K\n"
                       "max_tracked_messages=20\n"
                       "max_pending_events=30\n"
                       "socket_receive_buffer=4M\n"
                       "socket_send_buffer=1G\n";
    mdp::config c = mdp::config::from_string(text);
    CHECK_EQ(mdp::to_string(c.listen), std::string("127.0.0.1:4242"));
    CHECK(c.log.level == mdp::log_level::debug);
    CHECK_EQ(c.log.file, std::string("/tmp/mdp.log"));
    CHECK(c.peer_start_heartbeat_timeout == 45s);
    CHECK(c.peer_heartbeat_delay == 250ms);
    CHECK(c.peer_heartbeat_timeout == 7s);
    CHECK(c.max_confirmation_delay == 3ms);
    CHECK(c.packet_retransmission_timeout == 500ms);
    CHECK_EQ(c.retransmission_retry_limit, 4u);
    CHECK_EQ(c.max_message_size, 512u);
    CHECK_EQ(c.min_packet_size, 128u);
    CHECK_EQ(c.max_packet_size, 1024u);
    CHECK_EQ(c.max_enqueued_messages, 10u);
    CHECK_EQ(c.max_enqueued_packets, 2048u);
    CHECK_EQ(c.max_tracked_messages, 20u);
    CHECK_EQ(c.max_pending_events, 30u);
    CHECK_EQ(c.socket_receive_buffer, size_t(4) << 20);
    CHECK_EQ(c.socket_send_buffer, size_t(1) << 30);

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
    CHECK(throws_invalid([] { mdp::config::from_string("no_such_key=1"); }));
    CHECK(throws_invalid([] { mdp::config::from_string("max_message_size"); }));
    CHECK(throws_invalid([] { mdp::config::from_string("max_message_size=1\nmax_message_size=2"); }));
    CHECK(throws_invalid([] { mdp::config::from_string("max_message_size=-1"); }));
    CHECK(throws_invalid([] { mdp::config::from_string("max_message_size=12X"); }));
    CHECK(throws_invalid([] { mdp::config::from_string("max_message_size=99999999999999999999"); }));
    CHECK(throws_invalid([] { mdp::config::from_string("peer_heartbeat_delay=100"); }));
    CHECK(throws_invalid([] { mdp::config::from_string("peer_heartbeat_delay=1h"); }));
    CHECK(throws_invalid([] { mdp::config::from_string("log_level=loud"); }));
    CHECK(throws_invalid([] { mdp::config::from_string("listen=127.0.0.1"); }));
    CHECK(throws_invalid([] { mdp::config::from_string("listen=127.0.0.1:70000"); }));
    CHECK(throws_invalid([] { mdp::config::from_string("listen=[::1]:5000"); }));
    CHECK(throws_invalid([] { mdp::config::from_dict({ { "bogus", "1" } }); }));
    CHECK(throws_invalid([] { mdp::config::from_dict({ { "retransmission_retry_limit", "4294967296" } }); }));

    // Values the context cannot honour.
    CHECK(throws_invalid([] {
        mdp::config c;
        c.max_message_size = 2000; // larger than one packet
        mdp::context ctx(c);
    }));
    CHECK(throws_invalid([] {
        mdp::config c;
        c.filter = [](mdp::filter_direction, const mdp::endpoint&, std::span<const std::byte>) {
            return mdp::filter_verdict{};
        };
        mdp::context ctx(c);
    }));
    CHECK(throws_invalid([] {
        mdp::config c;
        c.listen = mdp::endpoint(asio::ip::make_address("::1"), 0);
        mdp::context ctx(c);
    }));
}

int main()
{
    round_trip();
    key_list_is_the_parsers();
    refused();
    return CHECK_RESULT();
}
