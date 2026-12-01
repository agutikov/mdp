// Minimal assertion helpers for test executables.
#pragma once

#include <cstdio>
#include <cstdlib>

namespace check {
inline int& failures()
{
    static int n = 0;
    return n;
}
} // namespace check

#define CHECK(cond)                                                                                                            \
    do {                                                                                                                       \
        if (!(cond)) {                                                                                                         \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond);                                      \
            ++check::failures();                                                                                               \
        }                                                                                                                      \
    } while (0)

#define CHECK_EQ(a, b) CHECK((a) == (b))

// Return value for main(): 0 when every check passed.
#define CHECK_RESULT() (check::failures() == 0 ? EXIT_SUCCESS : EXIT_FAILURE)
