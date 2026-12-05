#include "cpu.h"
#include "units.h"

#include <dirent.h>
#include <pthread.h>
#include <sched.h>
#include <sys/resource.h>
#include <unistd.h>

#include <cstdio>
#include <fstream>
#include <sstream>
#include <system_error>

namespace peer {

void pin_this_thread(const std::vector<int>& cpus)
{
    cpu_set_t set;
    CPU_ZERO(&set);
    for (int c : cpus) {
        if (c < 0 || c >= CPU_SETSIZE) {
            throw std::system_error(EINVAL, std::generic_category(), "cpu " + std::to_string(c));
        }
        CPU_SET(c, &set);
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
    auto ns = [](const timeval& t) {
        return static_cast<uint64_t>(t.tv_sec) * ns_per_s + static_cast<uint64_t>(t.tv_usec) * ns_per_us;
    };
    return { ns(ru.ru_utime), ns(ru.ru_stime) };
}

thread_cpu thread_cpu_now()
{
    thread_cpu out;
    DIR* d = opendir("/proc/self/task");
    if (!d) {
        return out;
    }
    double tick = static_cast<double>(sysconf(_SC_CLK_TCK));
    while (dirent* e = readdir(d)) {
        if (e->d_name[0] == '.') {
            continue;
        }
        std::ifstream f(std::string("/proc/self/task/") + e->d_name + "/stat");
        std::string line;
        if (!std::getline(f, line)) {
            continue;
        }
        auto open = line.find('('), close = line.rfind(')');
        if (open == std::string::npos || close == std::string::npos) {
            continue;
        }
        std::string comm = line.substr(open + 1, close - open - 1);
        std::istringstream rest(line.substr(close + 2));
        std::string tok;
        uint64_t utime = 0, stime = 0;
        for (int i = 0; rest >> tok; i++) { // tok 0 is field 3 (state)
            if (i == utime_token) {
                utime = std::stoull(tok);
            } else if (i == stime_token) {
                stime = std::stoull(tok);
                break;
            }
        }
        double s = static_cast<double>(utime + stime) / tick;
        if (comm == "mdp-recv") {
            out.recv_s += s;
        } else if (comm == "mdp-send") {
            out.send_s += s;
        } else {
            out.app_s += s;
        }
        out.known = true;
    }
    closedir(d);
    return out;
}

} // namespace peer
