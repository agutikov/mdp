#!/usr/bin/env python3
"""check_options_page.py: the table of docs/options.md against what it describes.

  tools/check_options_page.py [--check]

Fails when a row names a configuration key or build option that does not exist or states another default, when the values of a
build option's row are not its choices, or when a build option that changes how the library works has no row. The options that
only say what is built (INFRASTRUCTURE) have none.
"""
import os
import re
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import gen_config_docs  # noqa: E402

PAGE = os.path.join(ROOT, "docs", "options.md")
OPTIONS = os.path.join(ROOT, "meson_options.txt")
INFRASTRUCTURE = {"tests", "examples", "mdp_trace", "mutations", "src_warnings"}


def meson_options():
    """{name: (default, [choices])}"""
    out = {}
    for block in re.split(r"(?m)^option\(", open(OPTIONS, encoding="utf8").read())[1:]:
        name = re.match(r"'(\w+)'", block).group(1)
        value = re.search(r"value : ('([^']*)'|\w+)", block)
        choices = re.search(r"choices : \[([^\]]*)\]", block)
        out[name] = (value.group(2) if value.group(2) is not None else value.group(1),
                     re.findall(r"'([^']*)'", choices.group(1)) if choices else [])
    return out


def rows():
    found = re.findall(r"(?m)^\| `(\w+)` \| (key|build) \| `([^`]*)`[^|]*\| (.*) \|$", open(PAGE, encoding="utf8").read())
    if not found:
        raise SystemExit("check_options_page: no rows found in %s" % PAGE)
    return found


def problems():
    keys = {name: default for name, _kind, default, _status, _desc in gen_config_docs.keys()}
    build = meson_options()
    out = []
    listed = set()
    for name, kind, default, values in rows():
        listed.add((kind, name))
        if kind == "key":
            if name not in keys:
                out.append("`%s`: no such configuration key" % name)
            elif keys[name] != default:
                out.append("`%s`: the default of the key is `%s`, the page says `%s`" % (name, keys[name], default))
        elif name not in build:
            out.append("`%s`: no such build option" % name)
        else:
            if build[name][0] != default:
                out.append("`%s`: the default of the build option is `%s`, the page says `%s`" % (name, build[name][0], default))
            if re.findall(r"`([^`]*)`", values) != build[name][1]:
                out.append("`%s`: the choices of the build option are %s" % (name, ", ".join(build[name][1])))
    out += ["`%s`: a build option with no row" % name for name in sorted(set(build) - INFRASTRUCTURE) if ("build", name) not in listed]
    return out


def main():
    found = problems()
    for p in found:
        sys.stderr.write("check_options_page: docs/options.md: %s\n" % p)
    return 1 if found else 0


if __name__ == "__main__":
    sys.exit(main())
