// file_source: the command line of the file copy's sending half (boilerplate; the MDP use is in source.cc).
//
//   file_source IP PORT FILE
#include "filecopy.h"

#include "cli.h"
#include "run.h"

#include <cstdio>
#include <string>

int main(int argc, char* argv[])
{
    CLI::App app{ "Sends a file to file_sink as messages of 1 MiB. Exits with 0 when every message was delivered." };
    example::common_options common;
    common.add_to(app);
    std::string ip;
    std::string port;
    std::string file;
    app.add_option("ip", ip, "the sink's address")->required();
    app.add_option("port", port, "the sink's port")->required();
    app.add_option("file", file, "the file to send")->required()->check(CLI::ExistingFile);
    if (const auto status = example::parse(app, argc, argv)) {
        return *status;
    }

    return example::run("file_source", [&] {
        mdp::config cfg;
        common.apply(cfg);
        cfg.listen = mdp::resolve("127.0.0.1", "0");
        const filecopy::sent result = filecopy::source(cfg, mdp::resolve(ip, port), file);
        std::printf("delivered %llu of %llu messages (%llu bytes)\n",
                    static_cast<unsigned long long>(result.delivered),
                    static_cast<unsigned long long>(result.messages),
                    static_cast<unsigned long long>(result.bytes));
        return result.delivered == result.messages ? 0 : 1;
    });
}
