// chat_client: the command line of the chat client (boilerplate; the MDP use is in session.h).
//
//   chat_client IP PORT NAME [--plain]
#include "ui.h"

#include "cli.h"
#include "run.h"

#include <string>

int main(int argc, char* argv[])
{
    CLI::App app{ "A client of the chat room. Type a line to say it to the room; /msg NAME TEXT says it to one, /who lists who "
                  "is there, /quit and Ctrl-C leave. Exit status 1 when the server refused the name or did not answer." };
    example::common_options common("off"); // log lines would be written over the screen
    common.add_to(app);
    std::string ip;
    std::string port;
    std::string name;
    bool plain = false;
    app.add_option("ip", ip, "the server's address")->required();
    app.add_option("port", port, "the server's port")->required();
    app.add_option("name", name, "your name in the room: 1 to 32 of A-Z a-z 0-9 _ -")->required();
    app.add_flag(
        "--plain",
        plain,
        "read lines from standard input and write to standard output instead of drawing a screen; the end of the input leaves");
    if (const auto status = example::parse(app, argc, argv)) {
        return *status;
    }

    return example::run("chat_client", [&] {
        mdp::config cfg;
        common.apply(cfg);
        const mdp::endpoint server = mdp::resolve(ip, port);
        chat::session session(server, name, cfg);
        return plain ? chat::run_plain(session) : chat::run_screen(session, mdp::to_string(server));
    });
}
