#include "logger.h"

#include <cerrno>
#include <chrono>
#include <cstdarg>
#include <ctime>
#include <stdexcept>
#include <system_error>

namespace mdp {

const char* to_string(log_level level)
{
    switch (level) {
        case log_level::off:
            return "off";
        case log_level::error:
            return "error";
        case log_level::warn:
            return "warn";
        case log_level::info:
            return "info";
        case log_level::debug:
            return "debug";
        case log_level::trace:
            return "trace";
    }
    return "?";
}

log_level parse_log_level(const std::string& name)
{
    for (auto l : { log_level::off, log_level::error, log_level::warn, log_level::info, log_level::debug, log_level::trace }) {
        if (name == to_string(l)) {
            return l;
        }
    }
    throw std::invalid_argument("unknown log level '" + name + "' (off|error|warn|info|debug|trace)");
}

bool trace_compiled()
{
#ifdef MDP_TRACE
    return true;
#else
    return false;
#endif
}

} // namespace mdp

logger::logger(const mdp::log_config& cfg, std::string instance) :
    level_(cfg.level), callback_(cfg.callback), instance_(std::move(instance))
{
#ifndef MDP_TRACE
    if (level_ == mdp::log_level::trace) {
        level_ = mdp::log_level::debug;
    }
#endif
    if (!callback_ && !cfg.file.empty()) {
        file_ = std::fopen(cfg.file.c_str(), "a");
        if (!file_) {
            throw std::system_error(errno, std::generic_category(), "cannot open log file " + cfg.file);
        }
    }
}

logger::~logger()
{
    if (file_) {
        std::fclose(file_);
    }
}

void logger::set_instance(std::string instance)
{
    std::lock_guard<std::mutex> lock(mutex_);
    instance_ = std::move(instance);
}

void logger::log(mdp::log_level level, const char* component, const char* fmt, ...)
{
    char msg[1024];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);

    auto now = std::chrono::system_clock::now();
    auto us = std::chrono::duration_cast<std::chrono::microseconds>(now.time_since_epoch()).count();
    std::time_t secs = static_cast<std::time_t>(us / 1000000);
    std::tm tm;
    gmtime_r(&secs, &tm);
    char ts[80];
    std::snprintf(ts,
                  sizeof(ts),
                  "%04d-%02d-%02dT%02d:%02d:%02d.%06dZ",
                  tm.tm_year + 1900,
                  tm.tm_mon + 1,
                  tm.tm_mday,
                  tm.tm_hour,
                  tm.tm_min,
                  tm.tm_sec,
                  static_cast<int>(us % 1000000));

    std::lock_guard<std::mutex> lock(mutex_);
    std::string line = std::string(ts) + " " + mdp::to_string(level) + " " + instance_ + " " + component + " " + msg;
    if (callback_) {
        callback_(level, line);
    } else {
        std::FILE* out = file_ ? file_ : stderr;
        std::fprintf(out, "%s\n", line.c_str());
        std::fflush(out);
    }
}
