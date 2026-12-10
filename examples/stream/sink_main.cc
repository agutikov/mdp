// stream_sink: the command line of the stream's receiving half (boilerplate; the MDP use is in sink.cc).
//
//   stream_sink IP PORT COUNT [--check]
#include "stream.h"

#include "cli.h"
#include "run.h"

#include <chrono>
#include <cstdio>
#include <string>

int main(int argc, char* argv[])
{
    CLI::App app{
        "The receiving half of a stream: checks that every number from 0 to COUNT - 1 arrives once. Exits with 0 when "
        "they did."
    };
    example::common_options common;
    common.add_to(app);
    std::string ip;
    std::string port;
    uint64_t count = 0;
    bool check = false;
    unsigned idle = 10;
    app.add_option("ip", ip, "address to listen on")->required();
    app.add_option("port", port, "port to listen on (0: any)")->required();
    app.add_option("count", count, "messages to expect")->required();
    app.add_flag("--check", check, "also verify every word of every message (stream_source --check writes them)");
    app.add_option("--idle", idle, "give up when no message has arrived for this many seconds")->capture_default_str();
    if (const auto status = example::parse(app, argc, argv)) {
        return *status;
    }

    return example::run("stream_sink", [&] {
        mdp::config cfg;
        common.apply(cfg);
        cfg.listen = mdp::resolve(ip, port);
        const stream::received result = stream::sink(cfg, count, check, std::chrono::seconds(idle));
        std::printf("received %llu of %llu messages, %llu wrong or repeated\n",
                    static_cast<unsigned long long>(result.messages),
                    static_cast<unsigned long long>(count),
                    static_cast<unsigned long long>(result.wrong));
        return result.messages == count && result.wrong == 0 ? 0 : 1;
    });
}
