// Counts the operator new calls and bytes of the process it is preloaded into, and writes them when the process
// exits, to the file named by MDP_COUNT_ALLOCS_FILE (lines "name value"). Built only with -Dcount_allocs=true;
// used as LD_PRELOAD of mdp_peer by the allocation collector. Nothing in the library or in a release build knows it.
#include "count_new.h"

#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <unistd.h>

__attribute__((destructor)) static void write_counts()
{
    const char* path = std::getenv("MDP_COUNT_ALLOCS_FILE");
    if (!path) {
        return;
    }
    char text[256];
    int n = std::snprintf(text,
                          sizeof text,
                          "allocations %llu\nallocated_bytes %llu\ndeallocations %llu\n",
                          static_cast<unsigned long long>(g_allocations.load()),
                          static_cast<unsigned long long>(g_allocated_bytes.load()),
                          static_cast<unsigned long long>(g_deallocations.load()));
    int fd = ::open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd >= 0) {
        if (::write(fd, text, static_cast<size_t>(n)) < 0) {
            // nothing to do: the collector reports the file as missing
        }
        ::close(fd);
    }
}
