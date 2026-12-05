#include "options.h"
#include "runner.h"
#include "say.h"

#include <cstdio>
#include <exception>

int main(int argc, char* argv[])
{
    try {
        bool help = false;
        const peer::options opt = peer::parse_options(argc, argv, help);
        if (help) {
            peer::say(stdout, "{}", peer::usage());
            return 0;
        }
        return peer::run(opt);
    } catch (const std::exception& e) {
        // Nothing here can throw: there is no handler above.
        (void)std::fputs("mdp_peer: ", stderr);
        (void)std::fputs(e.what(), stderr);
        (void)std::fputs("\n(see --help)\n", stderr);
        return 2;
    }
}
