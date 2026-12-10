// The command line of both blockfile servers (boilerplate; the MDP use is in server.cc and server_simple.cc).
//
//   blockfile_server IP PORT FILE [--size BYTES[K|M|G]] [--release-after SECONDS]
#include "server.h"

#include "cli.h"
#include "run.h"

#include <chrono>
#include <cstdio>
#include <optional>
#include <string>

int main(int argc, char* argv[])
{
    CLI::App app{
        "Serves 4 KiB reads and writes of a mapped file to one client (blockfile_client). The first address that asks "
        "for the file owns it; any number of its ports are connections of that one client. Runs until SIGINT or "
        "SIGTERM, then prints what it served."
    };
    example::common_options common;
    common.add_to(app);
    std::string ip;
    std::string port;
    std::string path;
    std::optional<size_t> size;
    unsigned release_after = 3;
    app.add_option("ip", ip, "address to listen on")->required();
    app.add_option("port", port, "port to listen on (0: any)")->required();
    app.add_option("file", path, "the file; on a tmpfs the numbers are those of the protocol and the copies")->required();
    app.add_option("--size",
                   size,
                   "create the file with this size (a multiple of 4096); an existing file must already have it. "
                   "Without it the file must exist")
        ->transform(CLI::AsSizeValue(false));
    app.add_option(
           "--release-after", release_after, "seconds all the connections of the owner must be silent for the file to be free")
        ->capture_default_str();
    if (const auto status = example::parse(app, argc, argv)) {
        return *status;
    }

    return example::run(
        "blockfile_server",
        [&] {
            mdp::config cfg;
            common.apply(cfg);
            cfg.listen = mdp::resolve(ip, port);
            cfg.peer_heartbeat_timeout = std::chrono::seconds(release_after);
            blockfile::mapped_file file(path, size);
            example::stop_on_signals();
            const blockfile::served s = blockfile::serve(cfg, file);
            std::printf("served %llu reads, %llu writes in %llu confirmations; refused %llu; malformed %llu; not sent %llu\n",
                        static_cast<unsigned long long>(s.reads),
                        static_cast<unsigned long long>(s.writes),
                        static_cast<unsigned long long>(s.confirmations),
                        static_cast<unsigned long long>(s.refused),
                        static_cast<unsigned long long>(s.malformed),
                        static_cast<unsigned long long>(s.not_sent));
            return 0;
        },
        blockfile::mtu_hint);
}
