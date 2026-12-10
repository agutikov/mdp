// echo_client: the command line of the echo client (boilerplate; the MDP use is in client.cc).
//
//   echo_client IP PORT COUNT
#include "echo.h"

#include "cli.h"
#include "run.h"

#include <cstdio>
#include <string>

int main(int argc, char* argv[])
{
    CLI::App app{ "An echo client: sends COUNT messages to an echo server, one at a time, and waits for each to come back. "
                  "Exits with 0 when every message was echoed." };
    example::common_options common;
    common.add_to(app);
    std::string ip;
    std::string port;
    int count = 0;
    app.add_option("ip", ip, "the server's address")->required();
    app.add_option("port", port, "the server's port")->required();
    app.add_option("count", count, "messages to send")->required()->check(CLI::NonNegativeNumber);
    if (const auto status = example::parse(app, argc, argv)) {
        return *status;
    }

    return example::run("echo_client", [&] {
        mdp::config cfg;
        common.apply(cfg);
        cfg.listen = mdp::resolve("127.0.0.1", "0");
        const int echoed = echo::ask(cfg, mdp::resolve(ip, port), count);
        std::printf("echoed %d of %d messages\n", echoed, count);
        return echoed == count ? 0 : 1;
    });
}
