#!/usr/bin/env python3
"""check_links.py: every relative markdown link of the given files (or trees) points at a file or directory that exists.

    tools/check_links.py [PATH ...]      files or directories (every *.md below); default: the repository's own pages

Links in fenced code blocks and in inline code are examples, not links, and are skipped; so are `scheme:` links and pure
`#fragment` ones. A `#fragment` after a path is cut off (the anchors themselves are not checked). A link starting with `/` is
read from the repository root. Exit status 0 all resolve, 1 some do not (each printed as `file:line: target`).
"""
import os
import re
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
FENCE = re.compile(r"^\s*(```|~~~)")
LINK = re.compile(r"(?<!\\)\[[^\]]*\]\(<?([^)\s>]+)>?(?:\s+\"[^\"]*\")?\)")
INLINE_CODE = re.compile(r"`[^`]*`")
SCHEME = re.compile(r"^[A-Za-z][A-Za-z0-9+.-]*:")
DEFAULT = ("plans", "docs", "results", "README.md", "CLAUDE.md", "tools/bench/README.md", "tools/env/README.md")


def markdown_files(paths):
    for p in paths:
        if os.path.isdir(p):
            for d, dirs, files in os.walk(p):
                dirs[:] = sorted(x for x in dirs if x not in (".git", "build", "runs", "logs", "__pycache__", "node_modules"))
                for f in sorted(files):
                    if f.endswith(".md"):
                        yield os.path.join(d, f)
        elif os.path.isfile(p):
            yield p


def broken_links(path, root=ROOT):
    """(line, target) of every link of one file that does not resolve."""
    out = []
    in_fence = False
    with open(path, encoding="utf8") as fh:
        for n, line in enumerate(fh, 1):
            if FENCE.match(line):
                in_fence = not in_fence
                continue
            if in_fence:
                continue
            for m in LINK.finditer(INLINE_CODE.sub("", line)):
                t = m.group(1)
                if SCHEME.match(t) or t.startswith("#"):
                    continue
                t = t.split("#", 1)[0]
                if not t:
                    continue
                base = root if t.startswith("/") else os.path.dirname(os.path.abspath(path))
                if not os.path.exists(os.path.normpath(os.path.join(base, t.lstrip("/") if t.startswith("/") else t))):
                    out.append((n, m.group(1)))
    return out


def main(argv):
    paths = argv or [os.path.join(ROOT, p) for p in DEFAULT]
    bad = 0
    total = 0
    for f in markdown_files(paths):
        total += 1
        for n, t in broken_links(f):
            print("%s:%d: %s" % (os.path.relpath(f), n, t))
            bad += 1
    if bad:
        print("check_links: %d broken link(s) in %d file(s) read" % (bad, total), file=sys.stderr)
        return 1
    print("check_links: ok (%d files)" % total)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
