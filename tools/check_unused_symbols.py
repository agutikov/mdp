#!/usr/bin/env python3
"""Fails on a symbol of include/ or src/ that nothing refers to.

  tools/check_unused_symbols.py                 the compile database of build/ (meson setup build)
  tools/check_unused_symbols.py --build DIR     another build directory
  tools/check_unused_symbols.py --test-only     also list what only tests/ refers to (not a failure)
  tools/check_unused_symbols.py --root DIR      work on another tree (the self-test does)

What is checked: every constant and variable of namespace or class scope, type (class, struct, union, enum, alias,
concept), function and method, enumerator, field, and macro defined or declared in include/ or src/. A symbol is used
when something other than its own declaration and definition refers to it, in include/, src/, tests/, examples/ or
tools/ (the units of the compile database, parsed with libclang, so two symbols of one name are told apart). A
reference from inside the symbol's own body, from a member of the type itself or from a friend declaration is not a
use. The units of src/ are parsed twice, as built and with the trace and mutation code compiled in, and the uses of
both count. A structured binding uses every field of its type and a positional brace initializer the fields it fills.
Where libclang resolves no symbol, the name is enough: a member named in dependent template code uses every member
of that name; a C++ file of tools/, tests/ or examples/ that no unit of the database reaches is parsed with the
library's flags, and if it does not parse, its words count. Macros are looked for as words in the text (a name that a
## paste could form counts as used).

A configuration field (a field of the structs in CONFIG_STRUCTS) is used only when the code of the library or of the
peer reads or writes it: the file that gives it its text form or its command line flag does not count, and neither
does a test that sets it.

Exempt, because the language or a library calls them without naming them: main, constructors, destructors, conversion
functions and operators, methods that override, deleted and defaulted functions, and the members of a specialization
of a template declared outside the tree.

Anything else that has to stay is marked where it is defined, on its line or the line above:

  // unused-symbol-ok: <reason>

Not seen: symbols that only refer to each other (each has a use), and what becomes unused once the reported ones are
gone (run again).

Needs the libclang python bindings and clang++ (for its resource directory). Exit 0: nothing unused; 1: unused
symbols; 2: the check could not be made (no compile database, a unit that does not parse, a file of include/ or src/
that no unit reaches); 77: SKIPPED, the host has no libclang.
"""
import argparse
import concurrent.futures
import ctypes
import json
import os
import re
import shlex
import shutil
import subprocess
import sys

DEFAULT_ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
PRODUCT_DIRS = ("include", "src")
USER_DIRS = ("include", "src", "tests", "examples", "tools")
SOURCE_SUFFIXES = (".h", ".hpp", ".cc", ".cpp")
# structs whose fields are configuration, with the file that parses them: a use there does not count
CONFIG_STRUCTS = {
    "mdp::config": "src/mdp/config.cc",
    "mdp::log_config": "src/mdp/config.cc",
    "peer::options": "src/peer/options.cc",
}
# the second parse of the units of src/: the code that only some builds compile
FEATURE_ARGS = ["-DMDP_TRACE", "-DMDP_MUTATIONS", "-USPDLOG_ACTIVE_LEVEL", "-DSPDLOG_ACTIVE_LEVEL=SPDLOG_LEVEL_TRACE"]
SUPPRESS = re.compile(r"//\s*unused-symbol-ok:\s*(\S.*)")
SKIP = 77


def load_cindex():
    try:
        import clang.cindex as ci
        ci.Index.create()
    except Exception as e:  # ImportError, or the shared library cannot be loaded
        return None, str(e)
    return ci, ""


def resource_dir():
    clang = shutil.which("clang++") or shutil.which("clang")
    if not clang:
        return None
    return subprocess.run([clang, "-print-resource-dir"], capture_output=True, text=True, check=True).stdout.strip()


def parser_args(entry, resource):
    """The arguments of a compile database entry as libclang takes them."""
    tokens = list(entry["arguments"]) if "arguments" in entry else shlex.split(entry["command"])
    if os.path.basename(tokens[0]) in ("ccache", "sccache"):
        tokens = tokens[1:]
    args, skip = [], False
    source = os.path.normpath(os.path.join(entry["directory"], entry["file"]))
    for t in tokens[1:]:
        if skip:
            skip = False
        elif t in ("-o", "-MF", "-MQ", "-MT"):
            skip = True
        elif t in ("-c", "-MD", "-MMD", "-Werror", "-fdiagnostics-color=always"):
            pass
        elif not t.startswith("-") and os.path.normpath(os.path.join(entry["directory"], t)) == source:
            pass
        elif t.startswith("-W"):
            pass
        else:
            args.append(t)
    return source, args + ["-working-directory", entry["directory"], "-resource-dir", resource, "-w"]


class Unit:
    """One translation unit: the symbols of the tree it declares, the references it makes."""

    def __init__(self, ci, root, build, base):
        self.ci = ci
        self.root = root
        self.build = build
        self.base = base  # the directory the unit is compiled in: relative file names are under it
        self.defs = {}   # key -> record
        self.refs = {}   # key -> set of files that refer to it
        self.files = set()
        self.names = {}  # member name that dependent code names -> set of files
        self.paths = {}
        K = ci.CursorKind
        self.functions = {K.FUNCTION_DECL, K.CXX_METHOD, K.FUNCTION_TEMPLATE}
        self.implicit = {K.CONSTRUCTOR, K.DESTRUCTOR, K.CONVERSION_FUNCTION}
        self.records = {K.STRUCT_DECL, K.CLASS_DECL, K.UNION_DECL, K.CLASS_TEMPLATE,
                        K.CLASS_TEMPLATE_PARTIAL_SPECIALIZATION}
        self.types = self.records | {K.ENUM_DECL, K.TYPEDEF_DECL, K.TYPE_ALIAS_DECL, K.TYPE_ALIAS_TEMPLATE_DECL}
        if hasattr(K, "CONCEPT_DECL"):
            self.types.add(K.CONCEPT_DECL)
        self.scopes = self.records | {K.TRANSLATION_UNIT, K.NAMESPACE, K.LINKAGE_SPEC}
        self.declarations = (self.functions | self.implicit | self.types
                             | {K.VAR_DECL, K.FIELD_DECL, K.ENUM_CONSTANT_DECL})
        self.references = {K.DECL_REF_EXPR, K.MEMBER_REF_EXPR, K.CALL_EXPR, K.TYPE_REF, K.TEMPLATE_REF, K.MEMBER_REF,
                           K.VARIABLE_REF, K.OVERLOADED_DECL_REF}

    def relative(self, name):
        """A path of the tree, or None; the copies of the public headers in the build tree are the headers."""
        if name not in self.paths:
            full = os.path.realpath(os.path.join(self.base, name))
            staged = os.path.join(self.build, "include") + os.sep
            if full.startswith(staged):
                rel = os.path.join("include", full[len(staged):])
            elif full.startswith(self.root + os.sep) and not full.startswith(self.build + os.sep):
                rel = os.path.relpath(full, self.root)
            else:
                rel = None
            if rel and rel.split(os.sep)[0] not in USER_DIRS:
                rel = None
            self.paths[name] = rel
        return self.paths[name]

    def where(self, cursor):
        f = cursor.location.file
        return self.relative(f.name) if f else None

    def key(self, cursor):
        c = cursor.canonical
        usr = c.get_usr()
        if not usr:
            return None
        rel = self.where(c)
        # what one source file declares for itself is not the same symbol as a like-named one of another file
        if rel and rel.endswith((".cc", ".cpp")) and self.private(c):
            return rel + "|" + usr
        return usr

    def private(self, cursor):
        """Declared with internal linkage, or inside something that is."""
        c = cursor
        while c is not None and c.kind != self.ci.CursorKind.TRANSLATION_UNIT:
            if c.linkage == self.ci.LinkageKind.INTERNAL or (c.kind == self.ci.CursorKind.NAMESPACE and c.is_anonymous()):
                return True
            c = c.semantic_parent
        return False

    def qualified(self, cursor):
        parts = []
        c = cursor
        while c is not None and c.kind != self.ci.CursorKind.TRANSLATION_UNIT:
            if c.spelling and not c.is_anonymous() and c.kind != self.ci.CursorKind.LINKAGE_SPEC:
                parts.append(c.spelling)
            c = c.semantic_parent
        return "::".join(reversed(parts))

    def parents(self, cursor):
        c = cursor.semantic_parent
        while c is not None and c.kind not in (self.ci.CursorKind.TRANSLATION_UNIT, self.ci.CursorKind.NAMESPACE):
            yield c
            c = c.semantic_parent

    def overrides(self, cursor):
        lib = self.ci.conf.lib
        lib.clang_getOverriddenCursors.argtypes = [self.ci.Cursor, ctypes.POINTER(ctypes.POINTER(self.ci.Cursor)),
                                                   ctypes.POINTER(ctypes.c_uint)]
        lib.clang_getOverriddenCursors.restype = None
        lib.clang_disposeOverriddenCursors.argtypes = [ctypes.POINTER(self.ci.Cursor)]
        found = ctypes.POINTER(self.ci.Cursor)()
        n = ctypes.c_uint(0)
        lib.clang_getOverriddenCursors(cursor, ctypes.byref(found), ctypes.byref(n))
        if found:
            lib.clang_disposeOverriddenCursors(found)
        return n.value > 0

    def foreign_specialization(self, cursor):
        for c in [cursor, *self.parents(cursor)]:
            t = c.specialized_template
            if t is not None and self.where(t) is None:
                return True
        return False

    def kind_of(self, c):
        """The kind a declaration is reported as, or None when it is not one the check looks at."""
        K = self.ci.CursorKind
        if c.kind in self.implicit or not c.spelling or c.spelling.startswith("("):
            return None
        parent = c.semantic_parent
        if c.kind in self.functions:
            if re.match(r"operator\b", c.spelling):
                return None
            if c.spelling == "main" and parent.kind == K.TRANSLATION_UNIT:
                return None
            if c.kind == K.CXX_METHOD and (c.is_default_method() or c.is_deleted_method() or self.overrides(c)):
                return None
            return "function"
        if c.kind == K.VAR_DECL:
            if parent.kind not in self.scopes:
                return None  # a local: the compiler's warnings cover it
            return "constant" if c.type.is_const_qualified() else "variable"
        if c.kind == K.FIELD_DECL:
            return "field"
        if c.kind == K.ENUM_CONSTANT_DECL:
            return "enumerator"
        if c.kind in self.types:
            if c.is_anonymous() or not c.is_definition() or c.kind == K.CLASS_TEMPLATE_PARTIAL_SPECIALIZATION:
                return None
            if c.kind in (K.TYPEDEF_DECL, K.TYPE_ALIAS_DECL) and parent.kind not in self.scopes:
                return None
            return "type"
        return None

    def declare(self, c, rel):
        kind = self.kind_of(c)
        if kind is None or self.foreign_specialization(c):
            return
        key = self.key(c)
        if key is None:
            return
        canonical = c.canonical
        place = (self.where(canonical) or rel, canonical.location.line)
        if key not in self.defs:
            record = {"kind": kind, "name": self.qualified(c), "file": place[0], "line": place[1], "places": set(),
                      "config": None, "member": c.semantic_parent.kind in self.records}
            if kind == "field":
                owner = self.qualified(c.semantic_parent)
                if owner in CONFIG_STRUCTS:
                    record["config"] = CONFIG_STRUCTS[owner]
            self.defs[key] = record
        self.defs[key]["places"].add((rel, c.location.line))

    def refer(self, c, rel, enclosing):
        ci = self.ci
        targets = []
        if c.kind == ci.CursorKind.OVERLOADED_DECL_REF:
            lib = ci.conf.lib
            lib.clang_getOverloadedDecl.restype = ci.Cursor
            for i in range(lib.clang_getNumOverloadedDecls(c)):
                d = lib.clang_getOverloadedDecl(c, i)
                d._tu = c._tu
                targets.append(d)
        else:
            r = c.referenced
            if r is not None:
                targets.append(r)
        for r in targets:
            # a use of a member of an instantiation is a use of the template's member
            seen = 0
            while r is not None and seen < 4:
                key = self.key(r)
                if key is not None and key not in enclosing:
                    self.refs.setdefault(key, set()).add(rel)
                r = r.specialized_template
                seen += 1

    def use(self, cursor, rel, enclosing):
        key = self.key(cursor)
        if key is not None and key not in enclosing:
            self.refs.setdefault(key, set()).add(rel)

    def fields(self, t):
        """The fields of the record type `t` (or a reference to it), as its template declares them."""
        K = self.ci.CursorKind
        t = t.get_canonical()
        if t.kind in (self.ci.TypeKind.LVALUEREFERENCE, self.ci.TypeKind.RVALUEREFERENCE):
            t = t.get_pointee()
        d = t.get_declaration()
        if d is None or d.kind == K.NO_DECL_FOUND:
            return []
        d = d.specialized_template or d
        d = d.get_definition() or d
        if self.where(d) is None:
            return []
        return [c for c in d.get_children() if c.kind == K.FIELD_DECL]

    def implicit_uses(self, c, rel, enclosing):
        """Uses that resolve to no symbol: structured bindings, positional initializers, dependent member names."""
        K = self.ci.CursorKind
        if c.kind == K.UNEXPOSED_DECL and c.spelling.startswith("["):
            for f in self.fields(c.type):
                self.use(f, rel, enclosing)
        elif c.kind == K.INIT_LIST_EXPR:
            items = list(c.get_children())
            if items and c.type.get_canonical().kind == self.ci.TypeKind.RECORD:
                # a designated initializer names its fields itself
                if not any(g.kind == K.MEMBER_REF for i in items for g in [i, *i.get_children()]):
                    for f in self.fields(c.type)[:len(items)]:
                        self.use(f, rel, enclosing)
        elif c.kind in (K.MEMBER_REF_EXPR, K.DECL_REF_EXPR) and c.referenced is None:
            words = [t.spelling for t in c.get_tokens()]
            if words:
                self.names.setdefault(words[-1], set()).add(rel)

    def walk(self, c, enclosing, friend):
        rel = self.where(c)
        if c.kind == self.ci.CursorKind.FRIEND_DECL:
            friend = True
        if rel is not None:
            self.files.add(rel)
            if c.kind in self.declarations:
                if rel.split(os.sep)[0] in PRODUCT_DIRS and not friend:
                    self.declare(c, rel)
                inner = set(enclosing)
                for d in [c, *self.parents(c)]:
                    key = self.key(d)
                    if key is not None:
                        inner.add(key)
                enclosing = frozenset(inner)
            elif not friend:
                if c.kind in self.references:
                    self.refer(c, rel, enclosing)
                self.implicit_uses(c, rel, enclosing)
        for child in c.get_children():
            self.walk(child, enclosing, friend)

    def run(self, source, args):
        index = self.ci.Index.create()
        try:
            tu = index.parse(source, args=args)
        except self.ci.TranslationUnitLoadError as e:
            return ["%s: %s" % (source, e)]
        errors = [str(d) for d in tu.diagnostics if d.severity >= self.ci.Diagnostic.Error]
        if errors:
            return ["%s: %s" % (source, e) for e in errors[:5]]
        for child in tu.cursor.get_children():
            if self.where(child) is not None:  # the system's and third parties' declarations are not walked
                self.walk(child, frozenset(), False)
        for inclusion in tu.get_includes():
            rel = self.relative(inclusion.include.name)
            if rel:
                self.files.add(rel)
        self.files.add(self.relative(source))
        return []


def parse_one(job):
    root, build, source, args = job
    ci, why = load_cindex()
    if ci is None:
        return {}, {}, {}, set(), [why]
    sys.setrecursionlimit(20000)
    base = args[args.index("-working-directory") + 1] if "-working-directory" in args else root
    unit = Unit(ci, root, build, base)
    errors = unit.run(source, args)
    return unit.defs, unit.refs, unit.names, unit.files, errors


class Uses:
    """The declarations and uses of all units together."""

    def __init__(self):
        self.defs, self.refs, self.names, self.files = {}, {}, {}, set()
        self.words = {}  # word -> files that do not parse and contain it

    def add(self, defs, refs, names, files):
        for key, record in defs.items():
            if key in self.defs:
                self.defs[key]["places"] |= record["places"]
            else:
                self.defs[key] = record
        for into, more in ((self.refs, refs), (self.names, names)):
            for key, where in more.items():
                into.setdefault(key, set()).update(where)
        self.files |= files

    def symbols(self):
        for key, record in self.defs.items():
            name = record["name"].rsplit("::", 1)[-1]
            used = set(self.refs.get(key, ())) | self.words.get(name, set())
            if record["member"] and record["kind"] != "type":
                used |= self.names.get(name, set())
            yield record, used


def tree_files(root, dirs):
    for top in dirs:
        for path, _, names in os.walk(os.path.join(root, top)):
            for n in sorted(names):
                if n.endswith(SOURCE_SUFFIXES):
                    yield os.path.relpath(os.path.join(path, n), root)


NOISE = re.compile(r'//[^\n]*|/\*.*?\*/|R"(?P<d>[^()\s]*)\(.*?\)(?P=d)"|"(?:\\.|[^"\\\n])*"'
                   r"|(?<![0-9A-Za-z_])'(?:\\.|[^'\\\n])+'", re.S)


def code_of(path):
    """The text without comments and literals, the line numbers kept."""
    with open(path, encoding="utf-8", errors="replace") as f:
        return NOISE.sub(lambda m: " " + "\n" * m.group(0).count("\n"), f.read())


def macros(root):
    """Macros of include/ and src/ that no other line of the tree names."""
    texts = {rel: code_of(os.path.join(root, rel)) for rel in tree_files(root, USER_DIRS)}
    defined = {}
    for rel, text in texts.items():
        if rel.split(os.sep)[0] not in PRODUCT_DIRS:
            continue
        for m in re.finditer(r"^[ \t]*#[ \t]*define[ \t]+([A-Za-z_]\w*)", text, re.M):
            defined.setdefault(m.group(1), []).append((rel, text.count("\n", 0, m.start()) + 1))
    uses = {name: set() for name in defined}
    for rel, text in texts.items():
        for prefix in re.findall(r"\b([A-Za-z_]\w*_)[ \t]*##", text):
            for name in uses:
                if name.startswith(prefix):
                    uses[name].add(rel)
        text = re.sub(r"^[ \t]*#[ \t]*(define|undef)[ \t]+[A-Za-z_]\w*", " ", text, flags=re.M)
        for word in set(re.findall(r"[A-Za-z_]\w*", text)) & uses.keys():
            uses[word].add(rel)
    out = []
    for name, places in defined.items():
        out.append(({"kind": "macro", "name": name, "file": places[0][0], "line": places[0][1], "places": set(places),
                     "config": None, "member": False}, uses[name]))
    return out


def suppressed(root, record, lines_cache):
    for rel, line in record["places"] | {(record["file"], record["line"])}:
        if rel not in lines_cache:
            with open(os.path.join(root, rel), encoding="utf-8", errors="replace") as f:
                lines_cache[rel] = f.read().split("\n")
        for n in (line - 1, line - 2):
            if 0 <= n < len(lines_cache[rel]) and SUPPRESS.search(lines_cache[rel][n]):
                return True
    return False


def counted(record, files):
    if record["config"] is None:
        return files
    return {f for f in files if f.startswith(("src" + os.sep, "include" + os.sep)) and f != record["config"]}


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--root", default=DEFAULT_ROOT)
    ap.add_argument("--build", help="build directory with compile_commands.json (default: <root>/build)")
    ap.add_argument("--test-only", action="store_true", help="also list the symbols only tests/ refers to")
    ap.add_argument("-j", "--jobs", type=int, default=os.cpu_count() or 1)
    opts = ap.parse_args()
    root = os.path.realpath(opts.root)
    build = os.path.realpath(opts.build or os.path.join(root, "build"))

    ci, why = load_cindex()
    resource = resource_dir()
    if ci is None or resource is None:
        print("SKIPPED: %s; unused-symbol check NOT run" % (why if ci is None else "clang++ not installed"),
              file=sys.stderr)
        return SKIP
    database = os.path.join(build, "compile_commands.json")
    if not os.path.exists(database):
        print("check_unused_symbols: %s missing (meson setup first)" % database, file=sys.stderr)
        return 2
    jobs, seen = [], set()
    probe = Unit(ci, root, build, root)
    with open(database) as f:
        entries = json.load(f)
    for entry in entries:
        source, args = parser_args(entry, resource)
        rel = probe.relative(source)
        if rel is None:
            continue
        variants = [args] + ([args + FEATURE_ARGS] if rel.startswith("src" + os.sep) else [])
        for v in variants:
            if (source, tuple(v)) not in seen:
                seen.add((source, tuple(v)))
                jobs.append((root, build, source, v))

    found, errors = Uses(), []
    with concurrent.futures.ProcessPoolExecutor(max_workers=max(1, min(opts.jobs, len(jobs) or 1))) as pool:
        for *result, errs in pool.map(parse_one, jobs):
            found.add(*result)
            errors += errs
        if errors:
            for e in sorted(set(errors))[:20]:
                print(e, file=sys.stderr)
            print("check_unused_symbols: FAIL: units that do not parse; nothing is claimed", file=sys.stderr)
            return 2
        unreached = [f for f in tree_files(root, PRODUCT_DIRS) if f not in found.files]
        if unreached or not found.defs:
            for f in unreached:
                print("%s: no unit of the compile database reaches this file" % f, file=sys.stderr)
            print("check_unused_symbols: FAIL: files not looked at; nothing is claimed", file=sys.stderr)
            return 2
        # programs built by their own scripts: their uses count, their declarations are not checked
        others = [f for f in tree_files(root, ("tests", "examples", "tools"))
                  if f.endswith((".cc", ".cpp")) and f not in found.files]
        library = next((j[3] for j in jobs if probe.relative(j[2]).startswith(os.path.join("src", "mdp", ""))),
                       ["-std=c++23", "-resource-dir", resource, "-w"])
        extra = ["-I" + os.path.join(root, d) for d in ("include", "src/mdp", "src/peer", "tests", "tools/bench")]
        loose = [(root, build, os.path.join(root, f), library + extra) for f in others]
        by_words = []
        for rel, (_, refs, names, _, errs) in zip(others, pool.map(parse_one, loose)):
            if errs:
                by_words.append(rel)
                for word in set(re.findall(r"[A-Za-z_]\w*", code_of(os.path.join(root, rel)))):
                    found.words.setdefault(word, set()).add(rel)
            else:
                found.add({}, refs, names, set())

    symbols = list(found.symbols()) + macros(root)
    unused, only_tests, marked, cache = [], [], 0, {}
    for record, where in symbols:
        used = counted(record, where)
        if not used:
            if suppressed(root, record, cache):
                marked += 1
            else:
                unused.append(record)
        elif all(f.startswith("tests" + os.sep) for f in used):
            only_tests.append(record)

    def show(records, what):
        for r in sorted(records, key=lambda r: (r["file"], r["line"], r["name"])):
            kind = "configuration field" if r["config"] else r["kind"]
            print("%s:%d: %s %s %s" % (r["file"], r["line"], what, kind, r["name"]))

    if opts.test_only:
        show(only_tests, "only tests use")
        print("check_unused_symbols: %d symbols that only tests/ uses" % len(only_tests))
    show(unused, "unused")
    total = ("%d symbols of include/ and src/, %d units parsed, %d files that do not parse searched by words, "
             "%d marked unused-symbol-ok" % (len(symbols), len(jobs) + len(loose) - len(by_words), len(by_words), marked))
    for rel in by_words:
        print("check_unused_symbols: %s does not parse with the library's flags: its words count as uses" % rel)
    if unused:
        print("check_unused_symbols: FAIL: %d unused (%s)" % (len(unused), total))
        return 1
    print("check_unused_symbols: ok (%s)" % total)
    return 0


if __name__ == "__main__":
    sys.exit(main())
