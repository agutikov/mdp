#!/usr/bin/env python3
"""flamegraph.py: folded stacks to a flame graph (SVG), deterministic, stamped with the hash of its source.

    flamegraph.py FOLDED... [--title T] [--out DIR]   one SVG next to (or in DIR) each folded file
    flamegraph.py --check PATH...                     every .svg under the paths: stamp present, equal to the hash of the
                                                      .folded file beside it, and the file is byte for byte what this
                                                      program renders from that source (exit 1 when not)

A folded file is one line per distinct stack: `frame;frame;frame COUNT` (root first), the format of Brendan Gregg's
stackcollapse. The picture is rendered here (no external tool exists on the host): the same source always gives the same bytes
(frames sorted by name, colours from a CRC of the name, no clock, no hash seed). The first line of the SVG is the stamp

    <!-- mdp-flamegraph source=NAME.folded sha256=<hash of the source> tool=flamegraph.py 1 -->

in the manner of the architecture pictures (tools/gen_diagrams.py). A frame narrower than 1 pixel is not drawn (its samples
are in its parent's width); the title carries the sample count. The graph reads bottom up: the root is the bottom row, the
leaf the top.
"""
import argparse
import hashlib
import html
import os
import re
import sys
import zlib

VERSION = "1"
WIDTH = 1400
ROW = 16
MIN_PX = 1.0
STAMP = re.compile(r"<!-- mdp-flamegraph source=(\S+) sha256=([0-9a-f]{64}) tool=flamegraph\.py (\S+) -->")
TITLE = re.compile(r'<text id="title"[^>]*>(.*?)</text>')


def read_folded(path):
    """{stack: count} of a folded file; a line that is not `stack count` is an error."""
    out = {}
    with open(path, "rb") as f:
        data = f.read()
    for n, line in enumerate(data.decode("utf-8").splitlines(), 1):
        if not line.strip():
            continue
        stack, _, count = line.rpartition(" ")
        if not stack or not count.isdigit():
            raise ValueError("%s:%d: not `stack count`: %r" % (path, n, line[:80]))
        out[stack] = out.get(stack, 0) + int(count)
    return out, hashlib.sha256(data).hexdigest()


def tree(folded):
    root = {"n": 0, "c": {}}
    for stack, n in folded.items():
        node = root
        node["n"] += n
        for frame in stack.split(";"):
            node = node["c"].setdefault(frame, {"n": 0, "c": {}})
            node["n"] += n
    return root


def colour(name):
    h = zlib.crc32(name.encode("utf-8"))
    return "hsl(%d,%d%%,%d%%)" % (10 + h % 40, 70 + (h >> 8) % 25, 52 + (h >> 16) % 14)


def render(folded, title, source_name, digest):
    """The SVG text. Frames are laid out left to right in name order, children above their parent."""
    root = tree(folded)
    total = root["n"]
    rects, depth_max = [], [0]

    def walk(node, name, x, depth):
        w = WIDTH * node["n"] / total
        if w < MIN_PX:
            return
        depth_max[0] = max(depth_max[0], depth)
        rects.append((x, depth, w, name, node["n"]))
        cx = x
        for k in sorted(node["c"]):
            walk(node["c"][k], k, cx, depth + 1)
            cx += WIDTH * node["c"][k]["n"] / total

    if total:
        walk(root, "all", 0.0, 0)
    height = (depth_max[0] + 3) * ROW
    out = ["<!-- mdp-flamegraph source=%s sha256=%s tool=flamegraph.py %s -->" % (source_name, digest, VERSION),
           '<svg xmlns="http://www.w3.org/2000/svg" width="%d" height="%d" font-family="monospace" font-size="11">' % (WIDTH, height),
           '<text id="title" x="4" y="12">%s (%d samples)</text>' % (html.escape(title), total)]
    for x, d, w, name, n in rects:
        y = height - (d + 1) * ROW
        out.append('<g><title>%s (%d samples, %.2f%%)</title><rect x="%.1f" y="%d" width="%.1f" height="%d" fill="%s" stroke="white" stroke-width="0.3"/>'
                   % (html.escape(name), n, 100.0 * n / total, x, y, w, ROW - 1, colour(name)))
        if w > 40:
            out.append('<text x="%.1f" y="%d">%s</text>' % (x + 2, y + ROW - 4, html.escape(name[: int(w / 6.6)])))
        out.append("</g>")
    out.append("</svg>")
    return "\n".join(out) + "\n"


def title_of(folded_path):
    return re.sub(r"\.folded$", "", os.path.basename(folded_path))


def write(folded_path, out_dir=None, title=None):
    folded, digest = read_folded(folded_path)
    if not folded:
        return None
    base = os.path.basename(folded_path)
    path = os.path.join(out_dir or os.path.dirname(os.path.abspath(folded_path)), re.sub(r"\.folded$", "", base) + ".svg")
    with open(path, "w", encoding="utf-8") as f:
        f.write(render(folded, title or title_of(folded_path), base, digest))
    return path


def check(paths):
    """Problems (a list of text) of every .svg under the paths."""
    svgs = []
    for p in paths:
        if os.path.isdir(p):
            for root, _, files in os.walk(p):
                svgs += [os.path.join(root, f) for f in files if f.endswith(".svg")]
        elif p.endswith(".svg"):
            svgs.append(p)
    errors = []
    for svg in sorted(svgs):
        with open(svg, encoding="utf-8") as f:
            text = f.read()
        m = STAMP.match(text)
        if not m:
            errors.append("%s: no stamp (mdp-flamegraph comment) on the first line" % svg)
            continue
        src = os.path.join(os.path.dirname(svg), m.group(1))
        if not os.path.exists(src):
            errors.append("%s: the source %s is missing" % (svg, m.group(1)))
            continue
        folded, digest = read_folded(src)
        if digest != m.group(2):
            errors.append("%s: stale: the stamp is not the hash of %s; run tools/profile/flamegraph.py" % (svg, m.group(1)))
            continue
        t = TITLE.search(text)
        title = html.unescape(re.sub(r" \(\d+ samples\)$", "", t.group(1))) if t else title_of(src)
        if render(folded, title, m.group(1), digest) != text:
            errors.append("%s: is not what flamegraph.py renders from %s" % (svg, m.group(1)))
    return errors, len(svgs)


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("paths", nargs="*")
    ap.add_argument("--check", action="store_true")
    ap.add_argument("--title")
    ap.add_argument("--out")
    a = ap.parse_args(argv)
    if a.check:
        errors, n = check(a.paths)
        for e in errors:
            print("flamegraph: FAIL: " + e, file=sys.stderr)
        print("flamegraph: %d picture(s) checked%s" % (n, "" if not errors else ", %d problem(s)" % len(errors)))
        return 1 if errors else 0
    if not a.paths:
        ap.error("folded files, or --check PATH")
    for p in a.paths:
        out = write(p, a.out, a.title)
        print(out or "%s: no samples, no picture" % p)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
