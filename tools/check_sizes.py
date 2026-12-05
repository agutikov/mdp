#!/usr/bin/env python3
"""Fails on a hardcoded size in include/mdp/ or src/mdp/.

  tools/check_sizes.py --list      the inventory: every number of the library's sources and its class
  tools/check_sizes.py --check     what run_tests.sh runs: exit 1 on a problem, each printed
  tools/check_sizes.py --write     rewrite the generated inventory of the sizes page
  --root DIR      another tree (the self-test builds one)
  --list-file F   the list of the numbers that stay (default tools/size_constants.txt)
  --page F        the sizes page (default: the PAGE below; "none": no page)

What is a number of the inventory, in the files include/mdp/*.h and src/mdp/*.{h,cc}, comments and strings left out:

  const    an integral constexpr declaration (any type but floating point and bool; a table counts), and a #define of
           one integer: one item, the numbers inside it with it
  literal  any other integer literal except 0 and 1; a literal that is a time (an argument of a std::chrono duration,
           or with a chrono suffix) also when it is 1. One item per file, enclosing function or type, and spelling,
           with the count of its occurrences
  key      a number in the default of a member of `struct config` whose name is a key of MDP_CONFIG_KEYS: the key's
           default, which needs no entry

Every const and literal item is listed in the list file, one line per item:

  class | file | item | reason

with the item as --list prints it, so a changed value, a new use or one use less is a difference. A class says why the
number is not a configuration key (CLASSES below). A line of the list that matches nothing in the tree fails too.

The sizes page holds the inventory as a table between two markers, generated from the same scan and list (--write),
and a table of the keys that size things, whose default and range are held to MDP_CONFIG_KEYS.

Not seen: a size written as 0 or 1 outside a constexpr or a time, one computed from system constants, and a number
in a string.
"""
import argparse
import collections
import glob
import os
import re
import sys

DEFAULT_ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
LIST_FILE = os.path.join("tools", "size_constants.txt")
PAGE = os.path.join("plans", "m0-poc", "p4a-code-review", "sizes.md")
SOURCES = ("include/mdp/*.h", "src/mdp/*.h", "src/mdp/*.cc")
CONFIG_HEADER = "include/mdp/config.h"

CLASSES = {
    "tunable": "hardcoded: becomes a configuration key",
    "wire": "fixed by the datagram format, or by what the protocol allows a key to be",
    "default": "the rule of a key's derived default",
    "range": "an end of the validated range of a configuration key",
    "time": "a delay, period or sleep, or the unit of one: sizes are keys, what a timer does is not",
    "unit": "a conversion of units, a radix or arithmetic: not a size of anything",
    "layout": "the shape of a record or table of the code or of a system interface",
    "system": "a limit of a system interface",
    "algorithm": "a constant of a published algorithm",
    "stats": "the form of the published statistics",
    "log": "how often a log line repeats; nothing is held or sent by it",
    "filter": "a default of a member of mdp::loss_filter_config, which the application sets",
    "test": "code of the mutation build only (tools/check_no_mutations.sh)",
}

KEYS_BEGIN = "<!-- check_sizes: keys begin -->"
KEYS_END = "<!-- check_sizes: keys end -->"
TABLE_BEGIN = "<!-- check_sizes: inventory begin -->"
TABLE_END = "<!-- check_sizes: inventory end -->"

TOKEN = re.compile(
    r"""(?P<lc>//(?:\\\n|[^\n])*)|(?P<bc>/\*.*?\*/)|(?P<raw>R"(?P<d>[^()\s]*)\(.*?\)(?P=d)")"""
    r"""|(?P<str>"(?:\\.|[^"\\\n])*")|(?P<num>(?<![\w.])\.?\d(?:[eEpP][+-]|'?[\w.])*)|(?P<chr>'(?:\\.|[^'\\\n])+')"""
    r"""|(?P<id>[A-Za-z_]\w*)|(?P<nl>\n)|(?P<cont>\\\n)|(?P<space>[ \t\r\f\v]+)|(?P<pair>::|<<)|(?P<punct>.)""",
    re.S,
)
INTEGER = re.compile(r"^(0[xX][0-9a-fA-F]+|0[bB][01]+|\d+)([uUlLzZ]*)(h|min|s|ms|us|ns)?$")
DURATIONS = {"hours", "minutes", "seconds", "milliseconds", "microseconds", "nanoseconds"}
CONTROL = {"if", "for", "while", "switch", "catch"}
NOT_A_NAME = {"__attribute__", "alignas", "decltype", "noexcept", "static_assert", "requires"}

Token = collections.namedtuple("Token", "kind text line")
Item = collections.namedtuple("Item", "file item count line")


def lex(text):
    """(code tokens, preprocessor directives as lists of tokens)."""
    code, directives, directive = [], [], None
    line, at_start = 1, True
    for m in TOKEN.finditer(text):
        kind, t = m.lastgroup, m.group()
        if kind == "d":
            kind = "raw"
        if kind == "nl":
            if directive is not None:
                directives.append(directive)
                directive = None
            at_start = True
        elif kind in ("space", "cont", "lc", "bc"):
            pass
        else:
            if kind == "punct" and t == "#" and at_start and directive is None:
                directive = []
            else:
                (code if directive is None else directive).append(Token(kind, t, line))
            at_start = False
        line += t.count("\n")
    if directive is not None:
        directives.append(directive)
    return code, directives


def integer(token):
    """(value, chrono suffix) of a number token that is an integer, or None."""
    m = INTEGER.match(token.text.replace("'", ""))
    if not m:
        return None
    digits = m[1]
    base = 8 if len(digits) > 1 and digits[0] == "0" and digits[1] not in "xXbB" else 0
    return int(digits, base), m[3]


def spell(tokens):
    """The canonical text of a run of tokens."""
    out, previous = "", ""
    for t in tokens:
        text = t.text.replace("'", "") if t.kind == "num" else t.text
        tight = text in (")", "}", "]", ",", ";", "::", ">", "{", "[", "<", ".") or previous in ("(", "{", "[", "<", "::", ".")
        tight = tight or (text == "(" and previous not in ("=", "*", "/", "+", "-", "|"))
        out += text if not out or tight else " " + text
        previous = text
    return out


def function_name(head):
    """The name of the function whose body a `{` after `head` opens, or None."""
    i, n = 0, len(head)
    while i < n:
        if head[i].text == "(":
            name = head[i - 1].text if i else ""
            if i >= 2 and head[i - 2].text == "operator":
                return "operator" + name
            if name in CONTROL:
                return None
            if name == "operator":
                return "operator()"
            if i and head[i - 1].kind == "id" and name not in NOT_A_NAME:
                return name
            depth = 0  # skip this group
            while i < n:
                depth += {"(": 1, ")": -1}.get(head[i].text, 0)
                if depth == 0:
                    break
                i += 1
        elif head[i].text == "=":
            return None
        i += 1
    return None


def opened_scope(head, inside_function):
    """(kind, name) of the scope a `{` after `head` opens."""
    if inside_function:
        return "block", ""
    words = [t.text for t in head]
    if "namespace" in words:
        return "namespace", "::".join(t.text for t in head[words.index("namespace") + 1:] if t.kind == "id")
    for i, w in enumerate(words):
        if w in ("class", "struct", "union", "enum"):
            j = i + 1
            if j < len(words) and words[j] in ("class", "struct"):
                j += 1
            if j >= len(words):
                return "class", ""
            if head[j].kind == "id" and (j + 1 == len(words) or words[j + 1] in (":", "final")):
                return "class", words[j]
    name = function_name(head)
    if name is not None:
        return "function", name
    if "=" in words:  # the body of a lambda that initialises a variable: the variable's
        i = words.index("=")
        if i and "[" in words[i:]:
            return "function", words[i - 1]
    return "block", ""


def scopes(code):
    """For every token: the names of the scopes it is in, and the index of the `{` of the innermost named one."""
    stack, head, out = [], [], []
    for index, t in enumerate(code):
        out.append((tuple(s for s in stack),))
        if t.text == "{":
            kind, name = opened_scope(head, any(s[0] == "function" for s in stack))
            stack.append((kind, name, index, head))
            head = []
        elif t.text == "}":
            head = stack.pop()[3] if stack and stack[-1][0] == "block" else []
            if stack and head == []:
                stack.pop()
        elif t.text == ";":
            head = []
        elif t.text == ":" and len(head) == 1 and head[0].text in ("public", "private", "protected"):
            head = []
        else:
            head.append(t)
    return [o[0] for o in out]


def owner(stack):
    names = [s[1] for s in stack if s[1]]
    if names and names[0].split("::")[0] == "mdp":
        names[0] = "::".join(names[0].split("::")[1:])
    return "::".join(n for n in names if n)


def declaration(code, i):
    """The integral constexpr object declared from the `constexpr` at code[i]: (first, name, equals, end), or None."""
    if i and code[i - 1].text == "if":
        return None
    first = i
    while first and code[first - 1].text in ("static", "inline", "const"):
        first -= 1
    angle, j = 0, i + 1
    while j < len(code):
        t = code[j].text
        if t == "<":
            angle += 1
        elif t == ">":
            angle -= 1
        elif angle <= 0 and t in ("=", "{", "(", ";"):
            break
        j += 1
    if j >= len(code) or code[j].text in ("(", ";") or code[j - 1].kind != "id":
        return None
    if {t.text for t in code[i + 1:j - 1]} & {"double", "float", "bool"}:
        return None
    depth, end = 0, j
    while end < len(code):
        t = code[end].text
        depth += {"(": 1, "[": 1, "{": 1, ")": -1, "]": -1, "}": -1}.get(t, 0)
        if t == ";" and depth == 0:
            break
        end += 1
    return first, j - 1, j, end


def is_time(code, i, suffix):
    if suffix:
        return True
    before = [t.text for t in code[max(0, i - 4):i]]
    if len(before) >= 2 and before[-1] in ("(", "{") and before[-2] in DURATIONS:
        return True
    return len(before) >= 3 and before[-1] in ("{", "=") and before[-3] in DURATIONS


def key_member(code, stack, i):
    """The member of struct config whose default code[i] is part of, or None."""
    named = [s for s in stack if s[1] and s[0] != "namespace"]
    if len(named) != 1 or named[0][:2] != ("class", "config"):
        return None
    body = named[0][2]
    start, depth = body + 1, 0
    for j in range(body + 1, i):
        t = code[j].text
        depth += {"{": 1, "}": -1}.get(t, 0)
        if t == ";" and depth == 0:
            start = j + 1
    for j in range(start, i):
        if code[j].text in ("=", "{"):
            return code[j - 1].text
    return None


def config_keys(root):
    """{key: (default, description)} of MDP_CONFIG_KEYS."""
    path = os.path.join(root, CONFIG_HEADER)
    if not os.path.exists(path):
        return {}
    m = re.search(r"#define MDP_CONFIG_KEYS\(X\)((?:[^\n]*\\\n)*[^\n]*)", open(path).read())
    if not m:
        return {}
    rows = re.findall(r'X\((\w+),\s*(\w+),\s*"((?:[^"\\]|\\.)*)",\s*(\w+),\s*"((?:[^"\\]|\\.)*)"\)', m.group(1))
    return {r[0]: (r[2], r[4]) for r in rows}


def scan_file(root, rel, keys):
    """(items that need an entry, items that are a key's default) of one file."""
    code, directives = lex(open(os.path.join(root, rel), encoding="utf-8").read())
    stacks = scopes(code)
    consts, literals, defaults = [], collections.OrderedDict(), []

    def literal(where, token, time):
        item = "literal %s%s in %s" % (token.text.replace("'", ""), " (time)" if time else "", where or "the file")
        n, line = literals.get(item, (0, token.line))
        literals[item] = (n + 1, line)

    covered = set()
    for i, t in enumerate(code):
        if t.text != "constexpr":
            continue
        d = declaration(code, i)
        if not d:
            continue
        first, name, equals, end = d
        init = code[equals:end]
        if len(init) > 1 and init[0].text == "=" and init[1].text == "[":  # a lambda: its numbers are their own
            text, last = "= (lambda)", equals
        elif len(init) > 24:
            numbers = [x.text for x in code[first:end] if x.kind == "num" and integer(x)]
            text, last = "= (long)%s" % (", numbers " + " ".join(numbers) if numbers else ""), end
        else:
            text, last = spell(init), end
        where = owner(stacks[i])
        qualified = (where + "::" if where else "") + code[name].text
        item = "const %s %s %s" % (spell(code[i + 1:name]), qualified, text)
        consts.append(Item(rel, item, 1, t.line))
        covered.update(range(first, last))

    for i, t in enumerate(code):
        if t.kind != "num" or i in covered:
            continue
        v = integer(t)
        if v is None:
            continue
        value, suffix = v
        time = is_time(code, i, suffix)
        if value == 0 or (value == 1 and not time):
            continue
        member = key_member(code, stacks[i], i) if rel == CONFIG_HEADER else None
        if member in keys:
            defaults.append(member)
            continue
        literal(owner(stacks[i]), t, time)

    for d in directives:
        if not d or d[0].text != "define" or len(d) < 2:
            continue
        name = d[1].text
        body = d[2:]
        if len(body) == 1 and body[0].kind == "num" and integer(body[0]):
            consts.append(Item(rel, "const #define %s = %s" % (name, body[0].text), 1, d[0].line))
            continue
        for t in body:
            if t.kind == "num" and integer(t) and integer(t)[0] > 1:
                literal("#define " + name, t, False)

    items = consts + [Item(rel, "%s x%d" % (item, n), n, line) for item, (n, line) in literals.items()]
    return sorted(items, key=lambda x: x.line), sorted(set(defaults), key=defaults.index)


def scan(root):
    keys = config_keys(root)
    items, defaults = [], []
    for pattern in SOURCES:
        for path in sorted(glob.glob(os.path.join(root, pattern))):
            rel = os.path.relpath(path, root)
            found, used = scan_file(root, rel, keys)
            items += found
            defaults += [(rel, k, keys[k][0]) for k in used]
    return items, defaults


def read_list(path):
    """({(file, item): (class, reason, line)}, problems)."""
    entries, problems = collections.OrderedDict(), []
    if not os.path.exists(path):
        return entries, ["%s: no such list" % path]
    for number, line in enumerate(open(path, encoding="utf-8"), 1):
        line = line.strip()
        if not line or line.startswith("#"):
            continue
        parts = line.split(" | ")
        if len(parts) < 4 or not all(p.strip() for p in parts):
            problems.append("%s:%d: expected `class | file | item | reason`" % (path, number))
            continue
        cls, rel, item, reason = parts[0], parts[1], " | ".join(parts[2:-1]), parts[-1]
        if cls not in CLASSES:
            problems.append("%s:%d: unknown class '%s' (%s)" % (path, number, cls, ", ".join(CLASSES)))
        if (rel, item) in entries:
            problems.append("%s:%d: listed twice: %s: %s" % (path, number, rel, item))
        entries[(rel, item)] = (cls, reason, number)
    return entries, problems


def inventory(items, defaults, entries):
    """The generated table of the sizes page."""
    def cell(text):
        return text.replace("|", "\\|")

    rows = ["| Class | File | Item | Reason |", "| --- | --- | --- | --- |"]
    for rel, key, default in defaults:
        rows.append("| key | `%s` | default of `%s` = `%s` | a configuration key |" % (rel, key, default))
    for x in items:
        cls, reason, _ = entries.get((x.file, x.item), ("**unlisted**", "", 0))
        rows.append("| %s | `%s` | `%s` | %s |" % (cls, x.file, cell(x.item), cell(reason)))
    return "\n".join(rows)


def between(text, begin, end):
    a, b = text.find(begin), text.find(end)
    if a < 0 or b < a:
        return None
    return a + len(begin), b


def check_keys_table(page_text, keys):
    """The rows `| `key` | `default` | LOW to HIGH | ...` of the page against MDP_CONFIG_KEYS."""
    span = between(page_text, KEYS_BEGIN, KEYS_END)
    if span is None:
        return ["the page has no table between '%s' and '%s'" % (KEYS_BEGIN, KEYS_END)]
    rows = re.findall(r"^\| `(\w+)` \| `([^`]*)` \| (\d+) to (\d+) \|", page_text[span[0]:span[1]], re.M)
    if not rows:
        return ["the table of keys of the page has no row"]
    problems = []
    for key, default, low, high in rows:
        if key not in keys:
            problems.append("the page names the key '%s', which MDP_CONFIG_KEYS does not have" % key)
            continue
        have, description = keys[key]
        if have != default:
            problems.append("key '%s': the page says default %s, MDP_CONFIG_KEYS %s" % (key, default, have))
        if "%s to %s" % (low, high) not in description:
            problems.append("key '%s': the page says range %s to %s, the description of the key does not" % (key, low, high))
    return problems


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    mode = ap.add_mutually_exclusive_group(required=True)
    mode.add_argument("--list", action="store_true")
    mode.add_argument("--check", action="store_true")
    mode.add_argument("--write", action="store_true")
    ap.add_argument("--root", default=DEFAULT_ROOT)
    ap.add_argument("--list-file")
    ap.add_argument("--page")
    a = ap.parse_args()
    list_file = a.list_file or os.path.join(a.root, LIST_FILE)
    page = a.page or os.path.join(a.root, PAGE)
    items, defaults = scan(a.root)
    entries, problems = read_list(list_file)

    if a.list:
        for rel, key, default in defaults:
            print("key | %s | default of %s = %s" % (rel, key, default))
        for x in items:
            cls, reason, _ = entries.get((x.file, x.item), ("UNLISTED", "", 0))
            print("%s | %s | %s%s" % (cls, x.file, x.item, " | " + reason if reason else ""))
        return 0

    table = "\n" + inventory(items, defaults, entries) + "\n"
    page_text = None
    if page != "none" and os.path.exists(page):
        page_text = open(page, encoding="utf-8").read()
    if a.write:
        if page_text is None or between(page_text, TABLE_BEGIN, TABLE_END) is None:
            print("check_sizes: %s has no place for the inventory" % page, file=sys.stderr)
            return 1
        start, stop = between(page_text, TABLE_BEGIN, TABLE_END)
        with open(page, "w", encoding="utf-8") as f:
            f.write(page_text[:start] + table + page_text[stop:])
        return 0

    found = {(x.file, x.item) for x in items}
    for x in items:
        if (x.file, x.item) not in entries:
            problems.append("%s:%d: a number that is neither a key default nor listed: %s\n    make it a configuration "
                            "key, or list it in %s as `class | %s | %s | reason`"
                            % (x.file, x.line, x.item, os.path.relpath(list_file, a.root), x.file, x.item))
    for (rel, item), (_, _, number) in entries.items():
        if (rel, item) not in found:
            problems.append("%s:%d: listed, but not in the tree: %s: %s" % (list_file, number, rel, item))
    if page_text is None:
        if page != "none":
            print("check_sizes: %s is not there: no page to check" % page)
    else:
        span = between(page_text, TABLE_BEGIN, TABLE_END)
        if span is None or page_text[span[0]:span[1]] != table:
            problems.append("%s: the inventory is out of date; run tools/check_sizes.py --write" % page)
        problems += check_keys_table(page_text, config_keys(a.root))
    for p in problems:
        print("check_sizes: %s" % p, file=sys.stderr)
    if problems:
        return 1
    print("check_sizes: ok (%d numbers listed, %d key defaults)" % (len(items), len(defaults)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
