#include "cpu.h"

#include "units.h"

#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <dirent.h>
#include <fstream>
#include <memory>
#include <pthread.h>
#include <sched.h>
#include <sstream>
#include <string>
#include <string_view>
#include <sys/resource.h>
#include <system_error>
#include <unistd.h>
#include <vector>

namespace peer {

namespace {

struct directory_closer
{
    void operator()(DIR* d) const { closedir(d); }
};

} // namespace

void pin_this_thread(const std::vector<int>& cpus)
{
    cpu_set_t set;
    CPU_ZERO(&set);
    for (const int c : cpus) {
        if (c < 0 || c >= CPU_SETSIZE) {
            throw std::system_error(EINVAL, std::generic_category(), "cpu " + std::to_string(c));
        }
        CPU_SET(static_cast<size_t>(c), &set);
    }
    if (sched_setaffinity(0, sizeof(set), &set) != 0) {
        throw std::system_error(errno, std::generic_category(), "pinning the application threads");
    }
}

void name_this_thread(const char* name)
{
    pthread_setname_np(pthread_self(), name);
}

// The CPU times of /proc/self/task/*/stat (fields 14 and 15), counted from the field after the command name (3).
constexpr int utime_token = 11;
constexpr int stime_token = 12;

process_cpu process_cpu_now()
{
    rusage ru{};
    getrusage(RUSAGE_SELF, &ru);
    const auto ns = [](const timeval& t) {
        return (static_cast<uint64_t>(t.tv_sec) * ns_per_s) + (static_cast<uint64_t>(t.tv_usec) * ns_per_us);
    };
    return { .user_ns = ns(ru.ru_utime), .system_ns = ns(ru.ru_stime) };
}

thread_cpu thread_cpu_now()
{
    thread_cpu out;
    const std::unique_ptr<DIR, directory_closer> tasks(opendir("/proc/self/task"));
    if (!tasks) {
        return out;
    }
    const auto tick = static_cast<double>(sysconf(_SC_CLK_TCK));
    while (const dirent* e = readdir(tasks.get())) {
        const std::string_view task{ std::data(e->d_name) };
        if (task.starts_with('.')) {
            continue;
        }
        std::ifstream f(std::string("/proc/self/task/").append(task).append("/stat"));
        std::string line;
        if (!std::getline(f, line)) {
            continue;
        }
        const auto open = line.find('(');
        const auto close = line.rfind(')');
        if (open == std::string::npos || close == std::string::npos) {
            continue;
        }
        const std::string comm = line.substr(open + 1, close - open - 1);
        std::istringstream rest(line.substr(close + 2));
        std::string tok;
        uint64_t utime = 0;
        uint64_t stime = 0;
        for (int i = 0; rest >> tok; i++) { // tok 0 is field 3 (state)
            if (i == utime_token) {
                utime = std::stoull(tok);
            } else if (i == stime_token) {
                stime = std::stoull(tok);
                break;
            }
        }
        const double s = static_cast<double>(utime + stime) / tick;
        if (comm == "mdp-recv") {
            out.recv_s += s;
        } else if (comm == "mdp-send") {
            out.send_s += s;
        } else {
            out.app_s += s;
        }
        out.known = true;
    }
    return out;
}

} // namespace peer
