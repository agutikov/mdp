#pragma once

// Affinity and CPU time of the peer's own threads.

#include <cstdint>
#include <string>
#include <vector>

namespace peer {

// Pins the calling thread (and the threads it creates afterwards) to `cpus`.
// Throws std::system_error.
void pin_this_thread(const std::vector<int>& cpus);

// Names the calling thread (at most 15 characters).
void name_this_thread(const char* name);

// CPU time of the process (getrusage), nanoseconds.
struct process_cpu
{
    uint64_t user_ns = 0;
    uint64_t system_ns = 0;
};
process_cpu process_cpu_now();

// CPU time per thread class from /proc/self/task/*/stat (clock tick
// resolution). known is false when /proc is not readable.
struct thread_cpu
{
    bool known = false;
    double recv_s = 0;
    double send_s = 0;
    double app_s = 0;
};
thread_cpu thread_cpu_now();

} // namespace peer
