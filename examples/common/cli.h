// Boilerplate, written once for every example: the command line. Every program of the examples is parsed with CLI11, and the
// options all of them have are the ones of `common_options`. Nothing here calls MDP except to fill in its configuration.
#pragma once

#include "mdp/config.h"

#include <CLI/CLI.hpp>

#include <cstddef>
#include <optional>
#include <string>

namespace example {

// The options of every example: how much the library logs and how much memory it takes.
struct common_options
{
    explicit common_options(std::string default_level = "warn") : log_level(std::move(default_level)) {}

    // Adds `--log-level` and `--memory-limit` to the command line of `app`.
    void add_to(CLI::App& app)
    {
        app.add_option(
               "--log-level", log_level, "off, error, warn, info, debug or trace (trace only in a library built with it)")
            ->capture_default_str();
        app.add_option(
               "--memory-limit",
               memory_limit,
               "memory the library takes when a context starts, all of it (config key memory_limit): BYTES or with K, M, G")
            ->transform(CLI::AsSizeValue(false)) // 1 K is 1024
            ->default_str(std::to_string(mdp::config{}.memory_limit));
    }

    // Puts them into the configuration of a context.
    void apply(mdp::config& cfg) const
    {
        cfg.log.level = mdp::parse_log_level(log_level);
        if (memory_limit) {
            cfg.memory_limit = *memory_limit;
        }
    }

    std::string log_level;
    std::optional<size_t> memory_limit; // empty: the library's default
};

// Parses the command line of `app`. Empty when the program goes on; else the exit status to return: 0 after --help, 2 after a
// mistake (CLI11 has said what it was).
inline std::optional<int> parse(CLI::App& app, int argc, char** argv)
{
    try {
        app.parse(argc, argv);
    } catch (const CLI::ParseError& e) {
        return app.exit(e) == 0 ? 0 : 2;
    }
    return std::nullopt;
}

} // namespace example
