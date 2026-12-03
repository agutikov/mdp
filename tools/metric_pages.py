"""Where the metric catalogue (docs/metrics/NN-*.md) defines a name: the definition links of the generated field tables.

A metric section of a page lists the counters and fields it is made from on its `**Names:**` line. `definitions()` maps
every such name to the metrics that list it, as relative links from a file in `docs/` or in `docs/metrics/`.
"""
import os
import re

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
DOCS = os.path.join(ROOT, "docs", "metrics")


def definitions():
    """{name: [(page file, metric id)]} in page order."""
    out = {}
    for f in sorted(os.listdir(DOCS)):
        if not re.match(r"\d\d-[a-z0-9-]+\.md$", f):
            continue
        metric = None
        for line in open(os.path.join(DOCS, f)).read().split("\n"):
            m = re.match(r"### `(\w+)`", line)
            if m:
                metric = m.group(1)
                continue
            if line.startswith("#"):
                metric = None
            m = re.match(r"- \*\*Names:\*\* (.*)$", line)
            if m and metric:
                for name in re.findall(r"`([^`]+)`", m.group(1)):
                    out.setdefault(name, [])
                    if (f, metric) not in out[name]:
                        out[name].append((f, metric))
    return out


def links(defs, name, prefix):
    """Markdown links to the metrics that define `name`; prefix is the path from the linking file to docs/metrics/."""
    return ", ".join("[`%s`](%s%s#%s)" % (m, prefix, f, m) for f, m in defs.get(name, []))


def paths(defs, name, prefix):
    """The same as relative paths with the anchor (for the schema files)."""
    return ["%s%s#%s" % (prefix, f, m) for f, m in defs.get(name, [])]
