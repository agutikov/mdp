#!/usr/bin/env python3
"""tools/gen_diagrams.py on a small tree: a green check, and one failure for each kind of damage.

Each case copies a minimal repository (a source file with a thread, a mutex, a queue and a loop; a dot file and a
PlantUML file; a page; the inventory) into a temporary directory, renders it, damages one thing and demands that
`--check` fails with the message meant for it. The last case runs the check on the real repository.
Skipped (exit status 77) when `dot` or `plantuml` is not installed.
"""
import os
import re
import shutil
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
GEN = os.path.join(ROOT, "tools", "gen_diagrams.py")

HEADER = """#pragma once
#include <deque>
#include <mutex>
#include <thread>
struct state
{
    std::mutex rx_mutex;
    std::deque<int> rx_queue;
    std::thread worker;
    static constexpr int slots = 16;
};
void worker_loop(state& s);
"""
SOURCE = """#include "state.h"
void worker_loop(state& s)
{
    for (;;) {
        std::lock_guard<std::mutex> lock(s.rx_mutex);
        s.rx_queue.pop_front();
    }
}
"""
DOT = 'digraph g { w [label="worker_loop thread worker"]; q [label="rx_queue under rx_mutex, 16 slots"]; w -> q; }\n'
PUML = "@startuml\nA -> B: worker_loop\n@enduml\n"
PAGE = """# Worker

![picture](flow.svg)

[sequence](seq.svg), sources [flow.dot](flow.dot), [seq.puml](seq.puml)

## Where in the code

- `src/mdp/state.h`: `state`, `rx_mutex`, `worker_loop`
- `src/mdp/state.cc`: `worker_loop`
"""
INVENTORY = """# test inventory
thread | src/mdp/state.h | worker | docs/architecture/flow.dot | | the worker thread
loop | src/mdp/state.cc | worker_loop | docs/architecture/flow.dot | | its loop
queue | src/mdp/state.h | rx_queue | docs/architecture/flow.dot | | the queue
mutex | src/mdp/state.h | rx_mutex | docs/architecture/flow.dot | | its mutex
fact | src/mdp/state.h | slots = (\\d+) | 16 | docs/architecture/flow.dot | slot count
"""


def installed(cmd):
    return shutil.which(cmd) is not None


class Tree(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.mkdtemp(prefix="gen_diagrams_")
        self.addCleanup(shutil.rmtree, self.tmp, True)
        for rel, text in {
            "src/mdp/state.h": HEADER,
            "src/mdp/state.cc": SOURCE,
            "docs/architecture/flow.dot": DOT,
            "docs/architecture/seq.puml": PUML,
            "docs/architecture/threads.md": PAGE,
            "tools/architecture_inventory.txt": INVENTORY,
        }.items():
            self.write(rel, text)
        self.run_gen().check_returncode()

    def path(self, rel):
        return os.path.join(self.tmp, rel)

    def write(self, rel, text):
        os.makedirs(os.path.dirname(self.path(rel)), exist_ok=True)
        with open(self.path(rel), "w") as f:
            f.write(text)

    def read(self, rel):
        with open(self.path(rel)) as f:
            return f.read()

    def run_gen(self, *args):
        return subprocess.run([sys.executable, GEN, "--root", self.tmp, *args], capture_output=True, text=True)

    def check_fails(self, *needles):
        p = self.run_gen("--check")
        self.assertEqual(p.returncode, 1, p.stdout + p.stderr)
        for n in needles:
            self.assertIn(n, p.stderr)
        return p

    def edit(self, rel, old, new):
        text = self.read(rel)
        self.assertIn(old, text)
        self.write(rel, text.replace(old, new))


class Check(Tree):
    def test_green_after_generation(self):
        p = self.run_gen("--check")
        self.assertEqual(p.returncode, 0, p.stdout + p.stderr)
        self.assertIn("gen_diagrams: ok", p.stdout)

    def test_rendering_has_the_hash_of_its_source(self):
        import hashlib

        svg = self.read("docs/architecture/flow.svg")
        m = re.search(r"<!-- mdp-diagram source=flow.dot sha256=([0-9a-f]{64}) tool=dot \S+ -->", svg)
        self.assertIsNotNone(m)
        self.assertEqual(m.group(1), hashlib.sha256(DOT.encode()).hexdigest())
        self.assertLess(svg.index("mdp-diagram"), svg.index("<svg"))

    def test_generation_is_repeatable(self):
        before = self.read("docs/architecture/seq.svg")
        self.run_gen().check_returncode()
        self.assertEqual(before, self.read("docs/architecture/seq.svg"))

    def test_seeded_stale_rendering(self):
        self.edit("docs/architecture/flow.dot", "w -> q", "q -> w")
        self.check_fails("flow.svg: stale")

    def test_seeded_stale_sequence(self):
        self.edit("docs/architecture/seq.puml", "A -> B", "B -> A")
        self.check_fails("seq.svg: stale")

    def test_missing_rendering(self):
        os.remove(self.path("docs/architecture/seq.svg"))
        self.check_fails("seq.puml: no rendering")

    def test_stamp_removed(self):
        svg = self.read("docs/architecture/flow.svg")
        self.write("docs/architecture/flow.svg", re.sub(r"<!-- mdp-diagram[^>]*-->\n", "", svg))
        self.check_fails("no stamp")

    def test_rendering_edited_under_a_right_stamp(self):
        svg = self.read("docs/architecture/flow.svg")
        self.write("docs/architecture/flow.svg", svg.replace("<g ", "<g data-edited='1' ", 1))
        self.check_fails("differs from a fresh rendering")

    def test_seeded_dead_function_name(self):
        self.edit("docs/architecture/threads.md", "`worker_loop`\n- `src/mdp/state.cc`", "`worker_loop`, `no_such_function`\n- `src/mdp/state.cc`")
        self.check_fails("dead name: `no_such_function` is not in src/mdp/state.h")

    def test_seeded_dead_file_name(self):
        self.edit("docs/architecture/threads.md", "src/mdp/state.cc", "src/mdp/gone.cc")
        self.check_fails("dead file name: src/mdp/gone.cc")

    def test_renamed_function_in_the_source(self):
        for rel in ("src/mdp/state.h", "src/mdp/state.cc"):
            self.edit(rel, "worker_loop", "worker_main")
        self.check_fails("dead name: `worker_loop`")

    def test_page_with_a_picture_needs_the_section(self):
        self.write("docs/architecture/other.md", "# Other\n\n![x](flow.svg)\n")
        self.check_fails("other.md: shows a picture but has no section")

    def test_unlinked_picture(self):
        self.write("docs/architecture/lonely.dot", "digraph g { a -> b; }\n")
        self.run_gen().check_returncode()
        self.check_fails("lonely.dot: no page links it")

    def test_link_to_a_missing_file(self):
        self.edit("docs/architecture/threads.md", "[sequence](seq.svg)", "[sequence](nowhere.svg)")
        self.check_fails("nowhere.svg: no such file")


class Inventory(Tree):
    def test_new_mutex_is_not_in_the_picture(self):
        self.edit("src/mdp/state.h", "std::thread worker;", "std::thread worker;\n    std::mutex extra_mutex;")
        self.check_fails("mutex `extra_mutex` is in no picture")

    def test_new_thread_condvar_socket_queue_map(self):
        for decl, kind in (
            ("std::thread helper;", "thread"),
            ("std::condition_variable cv;", "condvar"),
            ("asio::ip::udp::socket sock;", "socket"),
            ("std::deque<int> backlog;", "queue"),
            ("std::map<int, int> index;", "map"),
            ("std::multimap<int, int> held;", "map"),
            ("std::set<int> due;", "map"),
        ):
            with self.subTest(kind=kind):
                text = HEADER.replace("std::thread worker;", "std::thread worker;\n    " + decl)
                self.write("src/mdp/state.h", text)
                p = self.check_fails()
                self.assertIn(f"{kind} `{decl.rstrip(';').split()[-1]}` is in no picture", p.stderr)

    def test_ignore_makes_a_local_acceptable(self):
        self.write("src/mdp/state.cc", SOURCE.replace("{\n    for", "{\n    std::deque<int> local;\n    for"))
        self.check_fails("queue `local` is in no picture")
        self.write("tools/architecture_inventory.txt", INVENTORY + "ignore | src/mdp/state.cc | local | a local\n")
        self.run_gen().check_returncode()
        self.assertEqual(self.run_gen("--check").returncode, 0)

    def test_listed_name_gone_from_the_source(self):
        self.edit("src/mdp/state.h", "std::deque<int> rx_queue;", "")
        self.check_fails("queue rx_queue: the scan of src/mdp/state.h does not find it")

    def test_token_gone_from_the_picture(self):
        self.edit("docs/architecture/flow.dot", "rx_queue under rx_mutex", "the queue under rx_mutex")
        self.run_gen().check_returncode()
        self.check_fails("does not show 'rx_queue'")

    def test_fact_changes_in_the_source(self):
        self.edit("src/mdp/state.h", "slots = 16", "slots = 32")
        self.check_fails("says 32, the inventory says 16")

    def test_fact_not_shown(self):
        self.edit("docs/architecture/flow.dot", "16 slots", "some slots")
        self.run_gen().check_returncode()
        self.check_fails("does not show 16")

    def test_inventory_page_edited_by_hand(self):
        self.edit("docs/architecture/inventory.md", "the worker thread", "a hand edit")
        self.check_fails("inventory.md: out of date")

    def test_unknown_kind(self):
        self.write("tools/architecture_inventory.txt", INVENTORY + "gadget | src/mdp/state.h | x | y | | z\n")
        self.check_fails("unknown kind 'gadget'")


class Repository(unittest.TestCase):
    def test_the_repository_is_green(self):
        p = subprocess.run([sys.executable, GEN, "--check"], capture_output=True, text=True, cwd=ROOT)
        self.assertEqual(p.returncode, 0, p.stdout + p.stderr)

    def test_the_generator_is_in_the_gate(self):
        with open(os.path.join(ROOT, "tools", "generators.list")) as f:
            self.assertIn("tools/gen_diagrams.py", [x.strip() for x in f])


if __name__ == "__main__":
    for tool in ("dot", "plantuml"):
        if not installed(tool):
            sys.stderr.write(f"\nSKIPPED: {tool} is not installed\n")
            sys.exit(77)
    unittest.main()
