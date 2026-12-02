// Starts two receivers in one process through the original public header.
#include "mdp.h"
#include <cstdio>
#include <cstdlib>
#include <unistd.h>

int main(int argc, char** argv)
{
    if (argc < 3)
        return 2;
    mdp_endpoint_t a(asio::ip::make_address("127.0.0.1"), atoi(argv[1]));
    mdp_endpoint_t b(asio::ip::make_address("127.0.0.1"), atoi(argv[2]));
    mdp_start_receiver(a);
    printf("first instance started\n");
    try {
        mdp_start_receiver(b);
        printf("second instance started\n");
    } catch (const std::exception& e) {
        printf("second instance in the same process: exception: %s\n", e.what());
    }
    fflush(stdout);
    _exit(0);
}
