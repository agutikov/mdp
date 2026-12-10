// file_sink: the command line of the file copy's receiving half (boilerplate; the MDP use is in sink.cc).
//
//   file_sink IP PORT FILE BYTES
#include "filecopy.h"

#include "cli.h"
#include "run.h"

#include <cstdio>
#include <string>

int main(int argc, char* argv[])
{
    CLI::App app{ "Receives a file from file_source and writes it to FILE (created or truncated). Exits with 0 when every "
                  "message of the BYTES of the file arrived once." };
    example::common_options common;
    common.add_to(app);
    std::string ip;
    std::string port;
    std::string file;
    uint64_t bytes = 0;
    app.add_option("ip", ip, "address to listen on")->required();
    app.add_option("port", port, "port to listen on (0: any)")->required();
    app.add_option("file", file, "the file to write")->required();
    app.add_option("bytes", bytes, "size of the file being sent")->required();
    if (const auto status = example::parse(app, argc, argv)) {
        return *status;
    }

    return example::run("file_sink", [&] {
        mdp::config cfg;
        common.apply(cfg);
        cfg.listen = mdp::resolve(ip, port);
        const filecopy::written result = filecopy::sink(cfg, file, bytes);
        const uint64_t count = (bytes + filecopy::message_bytes - 1) / filecopy::message_bytes;
        std::printf("received %llu of %llu messages, %llu wrong or repeated\n",
                    static_cast<unsigned long long>(result.messages),
                    static_cast<unsigned long long>(count),
                    static_cast<unsigned long long>(result.wrong));
        return result.messages == count && result.wrong == 0 ? 0 : 1;
    });
}
