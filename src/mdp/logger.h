#pragma once

// Per-instance logger. MDP_LOG(logger, level, component, fmt, ...) costs one
// comparison when the level is not enabled; MDP_TRACE exists only in a build
// with -Dmdp_trace=true and compiles to nothing otherwise.

#include "mdp/config.h"

#include <cstdio>
#include <mutex>
#include <string>

class logger
{
public:
    // `instance` is written on every line; throws std::system_error if the
    // log file cannot be opened.
    logger(const mdp::log_config& cfg, std::string instance);
    ~logger();

    logger(const logger&) = delete;
    logger& operator=(const logger&) = delete;

    bool enabled(mdp::log_level level) const { return level <= level_; }

    void set_instance(std::string instance);

    void log(mdp::log_level level, const char* component, const char* fmt, ...) __attribute__((format(printf, 4, 5)));

private:
    mdp::log_level level_;
    std::function<void(mdp::log_level, const std::string&)> callback_;
    std::FILE* file_ = nullptr;
    std::mutex mutex_;
    std::string instance_;
};

#define MDP_LOG(lg, level, component, ...)                                                                                     \
    do {                                                                                                                       \
        if ((lg).enabled(level)) {                                                                                             \
            (lg).log(level, component, __VA_ARGS__);                                                                           \
        }                                                                                                                      \
    } while (0)

#ifdef MDP_TRACE
#define MDP_TRACE_LOG(lg, component, ...) MDP_LOG(lg, mdp::log_level::trace, component, __VA_ARGS__)
#else
#define MDP_TRACE_LOG(lg, component, ...) ((void)0)
#endif
