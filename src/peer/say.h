#pragma once

// The text mdp_peer prints.

#include <cstdio>
#include <format>
#include <utility>

namespace peer {

// Writes formatted text to a C stream. A write that fails is let go: the exit status of a run says what the run was,
// not what became of its terminal (std::print reports a failed write by throwing).
template<class... Args>
void say(std::FILE* to, std::format_string<Args...> format, Args&&... args)
{
    (void)std::fputs(std::format(format, std::forward<Args>(args)...).c_str(), to);
}

} // namespace peer
