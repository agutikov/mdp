#!/usr/bin/env python3
"""Self-test of tools/check_sizes.py on small trees built here.

A tree whose only numbers are the defaults of keys passes. A new hardcoded size of every kind (an integral constexpr, a
#define, a literal in a function, a time of one unit, a default of a member that is no key) is caught and named; the
same number listed with a class and a reason passes; a changed value, a removed number whose line stays, an unknown
class and a malformed line fail. Numbers in comments and strings, 0 and 1 are not numbers of the inventory. A sizes
page is held to the tree: its generated inventory, and the default and range of every key its table names.
"""
import os
import subprocess
import sys
import tempfile

TOOL = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "tools", "check_sizes.py")

CONFIG = """#pragma once
#include <cstddef>
// clang-format off
#define MDP_CONFIG_KEYS(X) \\
    X(slots, count, "64", applied, "Slots; 1 to 4096")
// clang-format on
namespace mdp {
struct config
{
    // 77 in a comment is no number
    size_t slots = 64;
};
} // namespace mdp
"""

LIBRARY = """#include "mdp/config.h"
namespace mdp {
const char* text() { return "1234 is no number"; }
int zero_and_one(int x) { return x > 0 ? 1 : 0; }
} // namespace mdp
"""

PAGE = """# sizes

<!-- check_sizes: keys begin -->

| Key | Default | Range | Note |
| --- | --- | --- | --- |
| `slots` | `64` | 1 to 4096 | |

<!-- check_sizes: keys end -->

<!-- check_sizes: inventory begin -->
<!-- check_sizes: inventory end -->
"""

failures = 0


def expect(condition, what, output=""):
    global failures
    if not condition:
        failures += 1
        print("FAILED: %s\n%s" % (what, output), file=sys.stderr)


def write(root, path, text):
    full = os.path.join(root, path)
    os.makedirs(os.path.dirname(full), exist_ok=True)
    with open(full, "w", encoding="utf-8") as f:
        f.write(text)


def run(root, mode="--check", page="none"):
    p = subprocess.run([sys.executable, TOOL, mode, "--root", root, "--list-file", os.path.join(root, "list.txt"),
                        "--page", page], capture_output=True, text=True, timeout=60)
    return p.returncode, p.stdout + p.stderr


def tree(root, extra="", listed=""):
    write(root, "include/mdp/config.h", CONFIG)
    write(root, "src/mdp/lib.cc", LIBRARY + extra)
    write(root, "list.txt", "# comment\n" + listed)


# (the code added to the library, the item the check names, a changed form of the code)
SEEDS = [
    ("constexpr int most_peers = 512;\n", "const int most_peers = 512", "constexpr int most_peers = 1024;\n"),
    ("namespace mdp { struct s { static constexpr unsigned long cap = 100'000; }; }\n",
     "const unsigned long s::cap = 100000", "namespace mdp { struct s { static constexpr unsigned long cap = 7; }; }\n"),
    ("#define RING_SIZE 256\n", "const #define RING_SIZE = 256", "#define RING_SIZE 128\n"),
    ("namespace mdp { void f(int* v) { v[0] = 4096; } }\n", "literal 4096 in f x1",
     "namespace mdp { void f(int* v) { v[0] = 4096; v[1] = 4096; } }\n"),
    ("#include <chrono>\nvoid g() { auto d = std::chrono::milliseconds(1); (void)d; }\n", "literal 1 (time) in g x1",
     "#include <chrono>\nvoid g() { auto d = std::chrono::milliseconds(5); (void)d; }\n"),
    ("struct other { int depth = 32; };\n", "literal 32 in other x1", "struct other { int depth = 33; };\n"),
]


def main():
    with tempfile.TemporaryDirectory() as root:
        tree(root)
        code, out = run(root)
        expect(code == 0 and "0 numbers listed, 1 key defaults" in out, "a tree of key defaults passes", out)

        for added, item, changed in SEEDS:
            line = "unit | src/mdp/lib.cc | %s | a reason\n" % item
            tree(root, added)
            code, out = run(root)
            expect(code == 1 and "neither a key default nor listed: " + item in out, "caught: " + item, out)
            tree(root, added, line)
            code, out = run(root)
            expect(code == 0, "listed, it passes: " + item, out)
            tree(root, changed, line)
            code, out = run(root)
            expect(code == 1 and "listed, but not in the tree" in out and "neither a key default" in out,
                   "changed, both the line and the number are named: " + item, out)
            tree(root, "", line)
            code, out = run(root)
            expect(code == 1 and "listed, but not in the tree: src/mdp/lib.cc: " + item in out,
                   "removed, the line left behind fails: " + item, out)

        added, item, _ = SEEDS[0]
        for bad, what in (("whatever | src/mdp/lib.cc | %s | a reason\n" % item, "unknown class"),
                          ("unit | src/mdp/lib.cc | %s\n" % item, "expected `class | file | item | reason`"),
                          ("unit | src/mdp/lib.cc | %s | a\nunit | src/mdp/lib.cc | %s | b\n" % (item, item),
                           "listed twice")):
            tree(root, added, bad)
            code, out = run(root)
            expect(code == 1 and what in out, what, out)

        page = os.path.join(root, "page.md")
        tree(root, added, "unit | src/mdp/lib.cc | %s | a reason\n" % item)
        write(root, "page.md", PAGE)
        code, out = run(root, page=page)
        expect(code == 1 and "the inventory is out of date" in out, "an empty inventory is out of date", out)
        code, out = run(root, "--write", page)
        expect(code == 0, "the inventory is written", out)
        code, out = run(root, page=page)
        expect(code == 0, "the written page passes", out)
        written = open(page, encoding="utf-8").read()
        expect(item in written and "default of `slots` = `64`" in written, "the page lists the numbers", written)
        for old, new, what in (("| `slots` | `64` |", "| `slots` | `65` |", "the page says default 65"),
                               ("| 1 to 4096 |", "| 1 to 8192 |", "the page says range 1 to 8192"),
                               ("| `slots` | `64` |", "| `gone` | `64` |", "the page names the key 'gone'"),
                               ("a reason", "another", "the inventory is out of date")):
            write(root, "page.md", written.replace(old, new, 1))
            code, out = run(root, page=page)
            expect(code == 1 and what in out, what, out)

    if failures:
        print("test_check_sizes: %d failures" % failures, file=sys.stderr)
        return 1
    print("test_check_sizes: ok")
    return 0


if __name__ == "__main__":
    sys.exit(main())
