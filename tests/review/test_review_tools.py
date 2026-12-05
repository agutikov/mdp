#!/usr/bin/env python3
"""Self-test of the review checks.

tools/check_unused_symbols.py on small trees built here: a tree in which everything is used passes, in all the ways a
use can be written; a seeded unused constant, and a seeded unused symbol of every other kind, are each named; a
suppression counts only with its reason; what cannot be looked at fails instead of passing. Then the gate of
tools/review.py with made-up findings: a finding of a held check fails, a listed check without a finding fails, another
version of the tool is skipped by name.

On a host without the libclang bindings the first part says so and is skipped.
"""
import contextlib
import io
import json
import os
import subprocess
import sys
import tempfile
import tomllib

HERE = os.path.dirname(os.path.abspath(__file__))
TOOLS = os.path.join(HERE, "..", "..", "tools")
CHECK = os.path.join(TOOLS, "check_unused_symbols.py")
sys.path.insert(0, TOOLS)

# A tree with nothing unused. Every construct is a way to use a symbol that a simpler check would miss.
TREE = {
    "include/mdp/config.h": """#pragma once
namespace mdp {
struct config
{
    int read_by_library = 0;
};
} // namespace mdp
""",
    "src/mdp/limits.h": """#pragma once
constexpr int SLOTS = 1024;
#define PASTE_u unsigned
#define FIELD(t) PASTE_##t
""",
    "src/mdp/lib.h": """#pragma once
#include "mdp/config.h"
#include "limits.h"
namespace mdp {
struct bound
{
    int first;
    int second;
};
struct positional
{
    int third;
};
struct dependent
{
    int fourth = 0;
};
struct base
{
    virtual ~base() = default;
    virtual int overridden() const = 0;
};
struct derived : base
{
    derived() = default;
    int overridden() const override { return 1; }
    bool operator==(const derived&) const { return true; }
    explicit operator bool() const { return true; }
};
enum class kind { named };
// unused-symbol-ok: kept for the readers of the wire format
constexpr int marked = 1;
int run(const config& c);
int only_mutated();
int only_tested();
} // namespace mdp
""",
    "src/mdp/lib.cc": """#include "lib.h"
namespace mdp {
static int read(const auto& d)
{
    return d.fourth;
}
int only_mutated()
{
    return 2;
}
int only_tested()
{
    return 3;
}
int run(const config& c)
{
    bound b{};
    auto [x, y] = b;
    positional p{ 4 };
    (void)p;
    derived d;
    const base& r = d;
    FIELD(u) n = SLOTS;
#ifdef MDP_MUTATIONS
    n += only_mutated();
#endif
    return x + y + read(dependent{}) + r.overridden() + static_cast<int>(kind::named) + static_cast<int>(n) +
           c.read_by_library;
}
} // namespace mdp
""",
    "src/mdp/config.cc": """#include "mdp/config.h"
namespace mdp {
void parse(config& c)
{
    c.read_by_library = 1;
}
} // namespace mdp
""",
    "tests/t.cc": """#include "lib.h"
namespace mdp {
void parse(config& c);
}
int main()
{
    mdp::config c;
    mdp::parse(c);
    return mdp::run(c) + mdp::only_tested();
}
""",
}
UNITS = ("src/mdp/lib.cc", "src/mdp/config.cc", "tests/t.cc")

# what is added to the tree, and what the check must then name: (what, {file: text appended}, the lines it prints);
# the first file holds the unused symbols, tests/t.cc uses their neighbours
SEEDS = [
    ("unused constant", {"src/mdp/limits.h": "constexpr int CONFIRMATION_BATCH_SIZE = 1270;\n"},
     ["unused constant CONFIRMATION_BATCH_SIZE"]),
    ("unused function", {"src/mdp/lib.h": "namespace mdp { int nobody(); }\n"}, ["unused function mdp::nobody"]),
    ("a function only it calls",
     {"src/mdp/lib.h": "namespace mdp { inline int loop(int n) { return n ? loop(n - 1) : 0; } }\n"},
     ["unused function mdp::loop"]),
    ("unused method",
     {"src/mdp/lib.h": "namespace mdp { struct held { void idle(); void busy() {} }; }\n",
      "tests/t.cc": "void f() { mdp::held h; h.busy(); }\n"},
     ["unused function mdp::held::idle"]),
    ("a type only its members name", {"src/mdp/lib.h": "namespace mdp { struct lonely { lonely* next(); }; }\n"},
     ["unused type mdp::lonely", "unused function mdp::lonely::next"]),
    ("unused enumerator",
     {"src/mdp/lib.h": "namespace mdp { enum class two { a, b }; }\n",
      "tests/t.cc": "auto f() { return mdp::two::a; }\n"},
     ["unused enumerator mdp::two::b"]),
    ("unused field",
     {"src/mdp/lib.h": "namespace mdp { struct pair2 { int idle_field; int busy_field; }; }\n",
      "tests/t.cc": "int f(mdp::pair2& p) { return p.busy_field; }\n"},
     ["unused field mdp::pair2::idle_field"]),
    ("unused macro", {"src/mdp/limits.h": "#define NOBODY 1 // NOBODY in a comment, \"NOBODY\" in a string\n"},
     ["unused macro NOBODY"]),
    ("a mark without a reason", {"src/mdp/limits.h": "// unused-symbol-ok:\nconstexpr int bare = 1;\n"},
     ["unused constant bare"]),
    ("a like-named symbol of another file", {"src/mdp/config.cc": "namespace { constexpr int SLOTS = 1; }\n"},
     ["unused constant SLOTS"]),
]

checks = failures = 0


def expect(what, ok, text=""):
    global checks, failures
    checks += 1
    if not ok:
        failures += 1
        print("FAIL: %s\n%s" % (what, text))


def write(root, tree):
    for rel, text in tree.items():
        path = os.path.join(root, rel)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "w") as f:
            f.write(text)


def database(root, units):
    build = os.path.join(root, "build")
    os.makedirs(build, exist_ok=True)
    entries = [{"directory": build, "file": "../" + u,
                "command": "c++ -std=c++23 -I../include -I../src/mdp -Werror -c ../%s -o x.o" % u} for u in units]
    with open(os.path.join(build, "compile_commands.json"), "w") as f:
        json.dump(entries, f)


def check(tree, units=UNITS, extra=(), no_database=False):
    with tempfile.TemporaryDirectory() as root:
        write(root, tree)
        if not no_database:
            database(root, units)
        r = subprocess.run([sys.executable, CHECK, "--root", root, *extra], capture_output=True, text=True)
        return r.returncode, r.stdout + r.stderr


def unused_symbols():
    rc, out = check(TREE)
    if rc == 77:
        print(out.strip())
        print("SKIPPED: the self-test of check_unused_symbols.py NOT run")
        return
    expect("a tree with everything used passes", rc == 0, out)
    expect("and counts the marked symbol", "1 marked unused-symbol-ok" in out, out)
    for what, added, lines in SEEDS:
        tree = dict(TREE)
        for rel, text in added.items():
            tree[rel] += text
        rc, out = check(tree)
        found = [l for l in out.splitlines() if ": unused " in l]
        expect("%s: exit 1" % what, rc == 1, out)
        expect("%s: named, and nothing else" % what,
               sorted(l.split(": ", 1)[1] for l in found) == sorted(lines), out)
        expect("%s: at its file" % what, all(l.startswith(next(iter(added)) + ":") for l in found), out)

    # a configuration field that only the file of its string form and a test name is unused
    tree = dict(TREE)
    tree["include/mdp/config.h"] = tree["include/mdp/config.h"].replace(
        "int read_by_library = 0;", "int read_by_library = 0;\n    int only_parsed = 0;")
    tree["src/mdp/config.cc"] = tree["src/mdp/config.cc"].replace(
        "c.read_by_library = 1;", "c.read_by_library = 1;\n    c.only_parsed = 2;")
    tree["tests/t.cc"] = tree["tests/t.cc"].replace("mdp::parse(c);", "mdp::parse(c);\n    c.only_parsed = 3;")
    rc, out = check(tree)
    expect("a configuration key nothing reads is unused",
           rc == 1 and "unused configuration field mdp::config::only_parsed" in out, out)

    rc, out = check(TREE, extra=("--test-only",))
    expect("--test-only lists what only tests use", rc == 0 and "only tests use function mdp::only_tested" in out, out)

    # a program outside the compile database: parsed when it can be, searched by words when it cannot
    for text, what in (('#include "lib.h"\nint f() { return mdp::elsewhere(); }\n', "parsed"),
                       ('#include "no_such_header.h"\nint f() { return elsewhere(); }\n', "searched by words")):
        tree = dict(TREE)
        tree["src/mdp/lib.h"] += "namespace mdp { int elsewhere(); }\n"
        tree["tools/probe/probe.cc"] = text
        rc, out = check(tree)
        expect("a use in a program of tools/ counts (%s)" % what, rc == 0, out)

    tree = dict(TREE)
    tree["src/mdp/orphan.h"] = "#pragma once\nconstexpr int never_seen = 1;\n"
    rc, out = check(tree)
    expect("a header no unit reaches is not passed over", rc == 2 and "src/mdp/orphan.h" in out, out)
    tree = dict(TREE)
    tree["src/mdp/lib.cc"] += "not a declaration;\n"
    rc, out = check(tree)
    expect("a unit that does not parse is not passed over", rc == 2 and "do not parse" in out, out)
    rc, out = check(TREE, no_database=True)
    expect("a missing compile database is an error", rc == 2 and "compile_commands.json" in out, out)


# lists of the test's own: those of tools/review.toml may be empty
LISTS = """
[tidy]
version = "1"
open = ["a-listed-check", "another-listed-check"]
[cppcheck]
version = "1"
open = ["aListedId"]
"""


def review_gate():
    import review
    real = review.LISTS
    with tempfile.TemporaryDirectory() as root:
        review.LISTS = os.path.join(root, "review.toml")
        try:
            write(root, {"review.toml": LISTS})
            gate_on(review)
            write(root, {"review.toml": '[tidy]\nversion = "1"\nopen = []\n'})
            finding = {("src/mdp/a.cc", 1, 1, "a-check", "m")}
            with contextlib.redirect_stdout(io.StringIO()):
                expect("an empty list: no finding passes", review.gate("tidy", lambda: "1", set) == 0)
                expect("an empty list: any finding fails", review.gate("tidy", lambda: "1", lambda: finding) == 1)
        finally:
            review.LISTS = real


def gate_on(review):
    lists = tomllib.loads(LISTS)
    for name in ("tidy", "cppcheck"):
        version, held = lists[name]["version"], lists[name]["open"]
        findings = {("src/mdp/a.cc", i, 1, c, "m") for i, c in enumerate(held)}

        def verdict(found):
            out = io.StringIO()
            with contextlib.redirect_stdout(out):
                rc = review.gate(name, lambda: version, lambda: found)
            return rc, out.getvalue()

        rc, out = verdict(findings)
        expect("%s: findings of the open checks pass" % name, rc == 0, out)
        rc, out = verdict(findings | {("src/mdp/b.cc", 7, 1, "a-held-check", "m")})
        expect("%s: a finding of a held check fails and is shown" % name,
               rc == 1 and "src/mdp/b.cc:7:1: [a-held-check]" in out, out)
        rc, out = verdict({f for f in findings if f[3] != held[0]})
        expect("%s: a listed check without a finding fails" % name, rc == 1 and held[0] in out, out)
        try:
            review.gate(name, lambda: "0.1", lambda: findings)
            expect("%s: another version is skipped" % name, False)
        except review.Skipped as e:
            expect("%s: another version is skipped by name" % name, "0.1" in str(e), str(e))


unused_symbols()
review_gate()
print("test_review_tools: %d checks, %d failures" % (checks, failures))
sys.exit(1 if failures else 0)
