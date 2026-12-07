#!/usr/bin/env python3
"""Generates docs/config-keys.md from MDP_CONFIG_KEYS in include/mdp/config.h.

  tools/gen_config_docs.py           rewrite docs/config-keys.md
  tools/gen_config_docs.py --check   fail if the file differs from the header

The file is never edited by hand.
"""
import os
import re
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
HEADER = os.path.join(ROOT, "include", "mdp", "config.h")
OUT = os.path.join(ROOT, "docs", "config-keys.md")

KINDS = {
    "endpoint": "IPv4 `ip:port`",
    "duration": "duration, `<n>ms` or `<n>s`",
    "short_duration": "duration, `<n>us`, `<n>ms` or `<n>s`",
    "size": "bytes, optional `K`/`M`/`G` suffix",
    "count": "integer",
    "level": "log level",
    "cpu": "CPU number or `any`",
    "flag": "`true` or `false`",
    "text": "text",
}


def keys():
    text = open(HEADER).read()
    m = re.search(r"#define MDP_CONFIG_KEYS\(X\)((?:[^\n]*\\\n)*[^\n]*)", text)
    if not m:
        raise SystemExit("gen_config_docs: MDP_CONFIG_KEYS not found in %s" % HEADER)
    rows = re.findall(r'X\((\w+),\s*(\w+),\s*"((?:[^"\\]|\\.)*)",\s*(\w+),\s*"((?:[^"\\]|\\.)*)"\)', m.group(1))
    if not rows:
        raise SystemExit("gen_config_docs: no keys found")
    return rows


def build():
    lines = [
        "# Configuration keys",
        "",
        "Generated from `include/mdp/config.h` by `tools/gen_config_docs.py`; do not edit.",
        "",
        "`mdp::config::from_string()` reads `key=value` pairs separated by newlines or `;`",
        "(a line starting with `#` is a comment); `from_dict()` takes the same keys and",
        "values in a map; `to_string()` / `to_dict()` write every key. Keys that are not",
        "given keep the default. Status `applied` means the value changes what the library",
        "does; `reserved` means it is accepted and stored but not used yet.",
        "A duration of a hundred years or more counts as never: it is held there (for",
        "`peer_heartbeat_delay` and `packet_retransmission_timeout`, whose waits double",
        "`max_backoff_doublings` times, at that fraction of it), and a warning says so.",
        "",
        "| Key | Type | Default | Status | Meaning |",
        "| --- | --- | --- | --- | --- |",
    ]
    for name, kind, default, status, desc in keys():
        shown = "`%s`" % default if default else "(empty)"
        lines.append("| `%s` | %s | %s | %s | %s |" % (name, KINDS[kind], shown, status, desc))
    lines.append("")
    return "\n".join(lines)


def main():
    out = build()
    if "--check" in sys.argv[1:]:
        current = open(OUT).read() if os.path.exists(OUT) else ""
        if current != out:
            sys.stderr.write("gen_config_docs: %s is out of date; run tools/gen_config_docs.py\n" % OUT)
            sys.exit(1)
        return
    with open(OUT, "w") as f:
        f.write(out)


if __name__ == "__main__":
    main()
