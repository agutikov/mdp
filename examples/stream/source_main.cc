// stream_source: the command line of the stream's sending half (boilerplate; the MDP use is in source.cc).
//
//   stream_source IP PORT COUNT [--check]
#include "stream.h"

#include "cli.h"
#include "run.h"

#include <cstdio>
#include <string>

int main(int argc, char* argv[])
{
    CLI::App app{
        "The sending half of a stream: COUNT messages of one datagram, written in the library's slots and sent many to "
        "a call. Exits with 0 when every one was delivered."
    };
    example::common_options common;
    common.add_to(app);
    std::string ip;
    std::string port;
    uint64_t count = 0;
    bool check = false;
    app.add_option("ip", ip, "the sink's address")->required();
    app.add_option("port", port, "the sink's port")->required();
    app.add_option("count", count, "messages to send")->required();
    app.add_flag("--check", check, "fill every word of every message so that stream_sink --check can verify it");
    if (const auto status = example::parse(app, argc, argv)) {
        return *status;
    }

    return example::run("stream_source", [&] {
        mdp::config cfg;
        common.apply(cfg);
        cfg.listen = mdp::resolve("127.0.0.1", "0");
        const stream::delivered result = stream::source(cfg, mdp::resolve(ip, port), count, check);
        std::printf("delivered %llu of %llu messages\n",
                    static_cast<unsigned long long>(result.messages),
                    static_cast<unsigned long long>(count));
        return result.messages == count ? 0 : 1;
    });
}
