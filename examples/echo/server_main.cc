// echo_server: the command line of the echo server (boilerplate; the MDP use is in server.cc).
//
//   echo_server IP PORT [MESSAGES]
#include "echo.h"

#include "cli.h"
#include "run.h"

#include <cstdio>
#include <string>

int main(int argc, char* argv[])
{
    CLI::App app{ "An echo server: every message that arrives is sent back to the peer it came from. Runs until it has echoed "
                  "MESSAGES messages (default: until SIGINT or SIGTERM)." };
    example::common_options common;
    common.add_to(app);
    std::string ip;
    std::string port;
    long limit = -1;
    app.add_option("ip", ip, "address to listen on")->required();
    app.add_option("port", port, "port to listen on (0: any)")->required();
    app.add_option("messages", limit, "stop after this many messages");
    if (const auto status = example::parse(app, argc, argv)) {
        return *status;
    }

    return example::run("echo_server", [&] {
        mdp::config cfg;
        common.apply(cfg);
        cfg.listen = mdp::resolve(ip, port);
        example::stop_on_signals();
        const echo::served result = echo::serve(cfg, limit);
        std::printf("echoed %ld messages\n", result.echoed);
        return result.failed ? 1 : 0;
    });
}
