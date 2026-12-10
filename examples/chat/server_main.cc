// chat_server: the command line of the chat server (boilerplate; the MDP use is in server.cc).
//
//   chat_server IP PORT
#include "server.h"

#include "cli.h"
#include "run.h"

#include <string>

int main(int argc, char* argv[])
{
    CLI::App app{ "The server of a chat room: who is in it, in memory. Runs until SIGINT or SIGTERM." };
    example::common_options common("error");
    common.add_to(app);
    std::string ip;
    std::string port;
    app.add_option("ip", ip, "address to listen on")->required();
    app.add_option("port", port, "port to listen on (0: any)")->required();
    if (const auto status = example::parse(app, argc, argv)) {
        return *status;
    }

    return example::run("chat_server", [&] {
        mdp::config cfg;
        common.apply(cfg);
        cfg.listen = mdp::resolve(ip, port);
        example::stop_on_signals();
        chat::serve(cfg);
        return 0;
    });
}
