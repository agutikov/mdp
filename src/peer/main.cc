#include "options.h"
#include "runner.h"

#include <cstdio>
#include <stdexcept>

int main(int argc, char* argv[])
{
    bool help = false;
    try {
        peer::options opt = peer::parse_options(argc, argv, help);
        if (help) {
            fputs(peer::usage().c_str(), stdout);
            return 0;
        }
        return peer::run(opt);
    } catch (const std::exception& e) {
        fprintf(stderr, "mdp_peer: %s\n(see --help)\n", e.what());
        return 2;
    }
}
