#include "options.h"
#include "runner.h"
#include "say.h"

#include <cstdio>
#include <stdexcept>

int main(int argc, char* argv[])
{
    try {
        bool help = false;
        peer::options opt = peer::parse_options(argc, argv, help);
        if (help) {
            peer::say(stdout, "{}", peer::usage());
            return 0;
        }
        return peer::run(opt);
    } catch (const std::exception& e) {
        peer::say(stderr, "mdp_peer: {}\n(see --help)\n", e.what());
        return 2;
    }
}
