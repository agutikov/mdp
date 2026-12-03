#!/usr/bin/env python3
"""Renders the diagrams of the repository and checks the pages that explain them.

  tools/gen_diagrams.py                 render every *.dot and *.puml under docs/ and plans/ to a .svg next to it,
                                        and write docs/architecture/inventory.md
  tools/gen_diagrams.py --check         fail on a stale stamp, a missing rendering, a rendering that is not what the
                                        installed tool makes of its source (same tool version only), a dead file or
                                        function name in a page's "Where in the code" list, a page that does not link
                                        its pictures, an out-of-date inventory page, an inventory entry that no longer
                                        matches the source, and a thread, mutex, condition variable, socket, queue
                                        or map of src/mdp/ that the inventory does not list
  tools/gen_diagrams.py --root DIR      work on another tree (the tests do)

A rendering carries one XML comment before the <svg> element:

  <!-- mdp-diagram source=threads.dot sha256=<hash of the source> tool=dot 16.1.1 -->

Structure pictures are Graphviz `dot` files, sequences are PlantUML files (see the decision on diagram tooling in
plans/decisions/). Layout differs between tool versions, so a rendering is compared with a fresh one only when the
installed tool is the version named in the stamp; the hash of the source is always compared.

Pages are docs/architecture/*.md. A page has a section

  ## Where in the code
  - `src/mdp/receiver.cc`: `receiver_thread_loop`, `handle_datagram`

each bullet names a file and the identifiers that are in it (the last part of `a::b` is looked up). A page that
shows a picture (`![...](x.svg)`) must have the section.

The inventory (tools/architecture_inventory.txt, one record per line, fields separated by `|`, so no field contains one):

  thread|mutex|condvar|socket|queue|map|slots|ring|histogram | file | name | picture | token | role
      a declaration the scan of src/mdp/ finds; `token` (default: name) must appear in the picture; `role` is the
      text of the inventory page: what it is, who owns it, who pushes and pops, what it guards
  loop | file | function | picture | token | role        the function must be defined in the file
  ignore | file | name | reason                           a declaration the scan finds that is not a structure of
                                                          the data path (a local variable)
  fact | file | regex | value | shown-in | what           the regex (one group) must match `value` in the file, and
                                                          the file `shown-in` must contain `value`
"""
import argparse
import hashlib
import os
import re
import subprocess
import sys

DEFAULT_ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
DIAGRAM_ROOTS = ("docs", "plans")
PAGES_DIR = os.path.join("docs", "architecture")
INVENTORY = os.path.join("tools", "architecture_inventory.txt")
INVENTORY_PAGE = os.path.join(PAGES_DIR, "inventory.md")
SRC_DIR = os.path.join("src", "mdp")

STAMP = re.compile(r"<!-- mdp-diagram source=(\S+) sha256=([0-9a-f]{64}) tool=(.*?) -->")

KINDS = ("thread", "mutex", "condvar", "socket", "queue", "map", "slots", "ring", "histogram")
KIND_TITLE = {
    "thread": "Threads",
    "loop": "Loops",
    "socket": "Sockets and their holder",
    "queue": "Queues",
    "slots": "Slot arrays and datagram buffers",
    "ring": "Rings",
    "map": "Maps and sets",
    "mutex": "Mutexes",
    "condvar": "Condition variables",
    "histogram": "Histograms",
}

NAME = r"([A-Za-z_]\w*)"
SCANS = (
    ("thread", re.compile(r"\bstd::j?thread\s+" + NAME + r"\s*[;{=]"), None),
    ("mutex", re.compile(r"\bstd::(?:recursive_|shared_|timed_)?mutex\s+" + NAME + r"\s*[;{=(]"), None),
    ("condvar", re.compile(r"\bstd::condition_variable(?:_any)?\s+" + NAME + r"\s*[;{=(]"), None),
    ("socket", re.compile(r"\basio::ip::udp::socket\s+" + NAME + r"\s*[;{=(]"), None),
    ("socket", re.compile(r"\basio::io_context\s+" + NAME + r"\s*[;{=(]"), None),
    ("queue", re.compile(r"\bstd::(?:deque|queue|priority_queue)<[^;]*>\s+" + NAME + r"\s*[;{=(]"), None),
    ("map", re.compile(r"\bstd::(?:unordered_)?(?:multi)?(?:map|set)<[^;]*>\s+" + NAME + r"\s*[;{=(]"), None),
    ("slots", re.compile(r"\bstd::vector<(?:struct )?(?:mmsghdr|iovec|sockaddr_in|mdp_iovecs|tx_tag)>\s+" + NAME + r"\s*[;{=(]"), None),
    ("slots", re.compile(r"\bmdp::buffer\s+" + NAME + r"\s*;"), ("receiver.h", "sender.h")),
    ("ring", re.compile(r"\bstd::vector<message_record>\s+" + NAME + r"\s*[;{=(]"), None),
    ("histogram", re.compile(r"\bconcurrent_histogram\s+" + NAME + r"\s*\["), None),
)


def read(path):
    with open(path, encoding="utf-8") as f:
        return f.read()


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def rel(root, path):
    return os.path.relpath(path, root)


# ---- rendering ---------------------------------------------------------------------------------------------


def tool_for(path):
    if path.endswith(".dot"):
        return "dot"
    if path.endswith(".puml"):
        return "plantuml"
    raise ValueError(path)


def tool_version(tool):
    """The version the installed tool names, or None when it is not installed."""
    cmd = ["dot", "-V"] if tool == "dot" else ["plantuml", "-version"]
    try:
        p = subprocess.run(cmd, capture_output=True, text=True)
    except FileNotFoundError:
        return None
    m = re.search(r"version (\S+)", p.stdout + p.stderr)
    return f"{tool} {m.group(1)}" if m else None


def render(source_path):
    """The SVG of a source with the stamp; raises when the tool is missing or fails."""
    data = open(source_path, "rb").read()
    tool = tool_for(source_path)
    version = tool_version(tool)
    if version is None:
        raise RuntimeError(f"{tool} is not installed")
    cmd = ["dot", "-Tsvg"] if tool == "dot" else ["plantuml", "-tsvg", "-pipe"]
    p = subprocess.run(cmd, input=data, capture_output=True)
    if p.returncode != 0:
        raise RuntimeError(f"{source_path}: {tool} failed: {p.stderr.decode(errors='replace').strip()}")
    svg = p.stdout.decode("utf-8")
    stamp = f"<!-- mdp-diagram source={os.path.basename(source_path)} sha256={sha256(data)} tool={version} -->\n"
    at = svg.find("<svg")
    if at < 0:
        raise RuntimeError(f"{source_path}: the output of {tool} has no <svg> element")
    return svg[:at] + stamp + svg[at:]


def diagram_sources(root):
    found = []
    for top in DIAGRAM_ROOTS:
        for dirpath, dirnames, filenames in os.walk(os.path.join(root, top)):
            dirnames.sort()
            for name in sorted(filenames):
                if name.endswith((".dot", ".puml")):
                    found.append(os.path.join(dirpath, name))
    return found


def svg_of(source):
    return source.rsplit(".", 1)[0] + ".svg"


def check_renderings(root):
    errors, notes = [], []
    for src in diagram_sources(root):
        name = rel(root, src)
        svg = svg_of(src)
        if not os.path.exists(svg):
            errors.append(f"{name}: no rendering ({rel(root, svg)}); run tools/gen_diagrams.py")
            continue
        text = read(svg)
        m = STAMP.search(text)
        if not m:
            errors.append(f"{rel(root, svg)}: no stamp (mdp-diagram comment)")
            continue
        want = sha256(open(src, "rb").read())
        if m.group(1) != os.path.basename(src) or m.group(2) != want:
            errors.append(f"{rel(root, svg)}: stale: the stamp is not the hash of {name}; run tools/gen_diagrams.py")
            continue
        installed = tool_version(tool_for(src))
        if installed != m.group(3):
            notes.append(f"{name}: rendered with {m.group(3)}, installed {installed}: stamp checked, picture not compared")
            continue
        try:
            fresh = render(src)
        except RuntimeError as e:
            errors.append(str(e))
            continue
        if fresh != text:
            errors.append(f"{rel(root, svg)}: differs from a fresh rendering of {name}; run tools/gen_diagrams.py")
    return errors, notes


# ---- pages -------------------------------------------------------------------------------------------------


def page_files(root):
    d = os.path.join(root, PAGES_DIR)
    if not os.path.isdir(d):
        return []
    return [os.path.join(d, n) for n in sorted(os.listdir(d)) if n.endswith(".md") and n != "inventory.md"]


def where_in_code(text):
    """[(file, [names])] of the section `## Where in the code`, None when the page has none."""
    m = re.search(r"^## Where in the code\s*$(.*?)(?=^#|\Z)", text, re.M | re.S)
    if not m:
        return None
    items = []
    for line in m.group(1).splitlines():
        b = re.match(r"\s*[-*]\s+`([^`]+)`\s*:\s*(.*)$", line)
        if b:
            items.append((b.group(1), re.findall(r"`([^`]+)`", b.group(2))))
    return items


def defined(name, text):
    last = re.split(r"::|\.", name)[-1].rstrip("()")
    return re.search(r"(?<![\w])" + re.escape(last) + r"(?![\w])", text) is not None


def check_pages(root):
    errors = []
    linked = set()
    for page in page_files(root):
        pname = rel(root, page)
        text = read(page)
        for target in re.findall(r"\]\(([^)#\s]+)", text):
            if "://" in target:
                continue
            path = os.path.normpath(os.path.join(os.path.dirname(page), target))
            if not os.path.exists(path):
                errors.append(f"{pname}: link to {target}: no such file")
            linked.add(path)
        items = where_in_code(text)
        if items is None:
            if "![" in text:
                errors.append(f"{pname}: shows a picture but has no section '## Where in the code'")
            continue
        if not items:
            errors.append(f"{pname}: 'Where in the code' lists nothing")
        for file, names in items:
            path = os.path.join(root, file)
            if not os.path.isfile(path):
                errors.append(f"{pname}: dead file name: {file}")
                continue
            body = read(path)
            for n in names:
                if not defined(n, body):
                    errors.append(f"{pname}: dead name: `{n}` is not in {file}")
    for src in diagram_sources(root):
        if rel(root, src).startswith(PAGES_DIR) and not {src, svg_of(src)} & linked:
            errors.append(f"{rel(root, src)}: no page links it or its rendering")
    return errors


# ---- inventory ---------------------------------------------------------------------------------------------


def parse_inventory(root):
    path = os.path.join(root, INVENTORY)
    records, errors = [], []
    for n, line in enumerate(read(path).splitlines(), 1):
        if not line.strip() or line.lstrip().startswith("#"):
            continue
        f = [x.strip() for x in line.split("|")]
        kind = f[0]
        if kind in KINDS or kind == "loop":
            if len(f) != 6:
                errors.append(f"{INVENTORY}:{n}: {kind} needs 6 fields (kind | file | name | picture | token | role)")
                continue
            records.append(dict(kind=kind, file=f[1], name=f[2], picture=f[3], token=f[4] or f[2], role=f[5], line=n))
        elif kind == "ignore":
            if len(f) != 4:
                errors.append(f"{INVENTORY}:{n}: ignore needs 4 fields (ignore | file | name | reason)")
                continue
            records.append(dict(kind=kind, file=f[1], name=f[2], role=f[3], line=n))
        elif kind == "fact":
            if len(f) != 6:
                errors.append(f"{INVENTORY}:{n}: fact needs 6 fields (fact | file | regex | value | shown-in | what)")
                continue
            records.append(dict(kind=kind, file=f[1], regex=f[2], value=f[3], shown=f[4], role=f[5], line=n))
        else:
            errors.append(f"{INVENTORY}:{n}: unknown kind '{kind}'")
    return records, errors


def scan_source(root):
    """{(file relative to the root, name): kind} of the structures src/mdp/ declares."""
    found = {}
    d = os.path.join(root, SRC_DIR)
    for fname in sorted(os.listdir(d)):
        if not fname.endswith((".h", ".cc")):
            continue
        rpath = os.path.join(SRC_DIR, fname)
        for line in read(os.path.join(d, fname)).splitlines():
            code = line.split("//")[0]
            for kind, rx, only in SCANS:
                if only and fname not in only:
                    continue
                m = rx.search(code)
                if m:
                    found[(rpath, m.group(1))] = kind
    return found


def function_defined(name, text):
    return re.search(r"(?<![\w:])(?:\w+::)*" + re.escape(name) + r"\s*\(", text) is not None


def check_inventory(root):
    errors = []
    records, errs = parse_inventory(root)
    errors += errs
    scanned = scan_source(root)
    listed = {}
    for r in records:
        where = f"{INVENTORY}:{r['line']}"
        path = os.path.join(root, r["file"])
        if not os.path.isfile(path):
            errors.append(f"{where}: no such file {r['file']}")
            continue
        body = read(path)
        k = r["kind"]
        if k == "fact":
            m = re.search(r["regex"], body)
            if not m:
                errors.append(f"{where}: regex {r['regex']!r} does not match in {r['file']}")
            elif m.group(1) != r["value"]:
                errors.append(f"{where}: {r['file']} says {m.group(1)}, the inventory says {r['value']}")
            shown = os.path.join(root, r["shown"])
            if not os.path.isfile(shown):
                errors.append(f"{where}: no such file {r['shown']}")
            elif r["value"] not in read(shown):
                errors.append(f"{where}: {r['shown']} does not show {r['value']}")
            continue
        if k == "ignore":
            if scanned.get((r["file"], r["name"])) is None:
                errors.append(f"{where}: ignore {r['name']}: the scan of {r['file']} finds no such declaration")
            listed[(r["file"], r["name"])] = k
            continue
        if k == "loop":
            if not function_defined(r["name"], body):
                errors.append(f"{where}: loop {r['name']}: no such function in {r['file']}")
        else:
            if scanned.get((r["file"], r["name"])) != k:
                errors.append(f"{where}: {k} {r['name']}: the scan of {r['file']} does not find it as a {k}")
        pic = os.path.join(root, r["picture"])
        if not os.path.isfile(pic):
            errors.append(f"{where}: no such picture {r['picture']}")
        elif not re.search(r"(?<![\w])" + re.escape(r["token"]) + r"(?![\w])", read(pic)):
            errors.append(f"{where}: {r['picture']} does not show '{r['token']}' ({k} {r['name']})")
        listed[(r["file"], r["name"])] = k
    for (file, name), kind in sorted(scanned.items()):
        if (file, name) not in listed:
            errors.append(f"{file}: {kind} `{name}` is in no picture: add it to the pictures and to {INVENTORY}")
    return errors


def inventory_page(root):
    records, _ = parse_inventory(root)
    out = [
        "# Inventory of the structures of `src/mdp/`",
        "",
        "*Generated* by `tools/gen_diagrams.py` from `tools/architecture_inventory.txt`: do not edit. Every thread,",
        "loop, socket, queue, ring, slot array, map, set, mutex and condition variable that the sources of the",
        "library declare is listed here with the picture that shows it; `tools/gen_diagrams.py --check` fails when",
        "the source declares one that is not listed, and when a listed name or a picture's label no longer exists.",
        "",
    ]
    for kind in ("thread", "loop", "socket", "queue", "slots", "ring", "map", "mutex", "condvar", "histogram"):
        rows = [r for r in records if r["kind"] == kind]
        if not rows:
            continue
        out += [f"## {KIND_TITLE[kind]}", "", "| Name | Declared in | What it is | Picture |", "| --- | --- | --- | --- |"]
        for r in rows:
            pic = os.path.relpath(os.path.join(root, r["picture"]), os.path.join(root, PAGES_DIR)).replace(os.sep, "/")
            out.append(f"| `{r['name']}` | `{r['file']}` | {r['role']} | [{os.path.basename(pic)}]({svg_of(pic)}) |")
        out.append("")
    facts = [r for r in records if r["kind"] == "fact"]
    if facts:
        out += ["## Numbers the pictures show", "", "| Value | Where in the source | Meaning |", "| --- | --- | --- |"]
        for r in facts:
            out.append(f"| {r['value']} | `{r['file']}` | {r['role']} |")
        out.append("")
    return "\n".join(out)


def check_inventory_page(root):
    path = os.path.join(root, INVENTORY_PAGE)
    if not os.path.exists(path):
        return [f"{INVENTORY_PAGE}: missing; run tools/gen_diagrams.py"]
    if read(path) != inventory_page(root):
        return [f"{INVENTORY_PAGE}: out of date; run tools/gen_diagrams.py"]
    return []


# ---- main --------------------------------------------------------------------------------------------------


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--check", action="store_true")
    ap.add_argument("--root", default=DEFAULT_ROOT)
    args = ap.parse_args(argv)
    root = os.path.abspath(args.root)
    if not args.check:
        for src in diagram_sources(root):
            with open(svg_of(src), "w", encoding="utf-8") as f:
                f.write(render(src))
            print(f"rendered {rel(root, svg_of(src))}")
        if os.path.exists(os.path.join(root, INVENTORY)):
            with open(os.path.join(root, INVENTORY_PAGE), "w", encoding="utf-8") as f:
                f.write(inventory_page(root))
            print(f"wrote {INVENTORY_PAGE}")
        return 0
    errors, notes = check_renderings(root)
    errors += check_pages(root)
    if os.path.exists(os.path.join(root, INVENTORY)):
        errors += check_inventory(root)
        errors += check_inventory_page(root)
    for n in notes:
        print(f"note: {n}")
    for e in errors:
        print(f"gen_diagrams: FAIL: {e}", file=sys.stderr)
    if errors:
        return 1
    print("gen_diagrams: ok")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
