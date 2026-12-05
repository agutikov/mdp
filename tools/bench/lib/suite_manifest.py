"""The suite's manifest (tools/bench/suite.toml): parser, validation, and the text of `plan`, `check` and `preflight`.

The manifest lists, in run order, everything the baseline stages measured or derived. This module reads it, checks it against
what it names (the sweep files, the profile configurations, the readers, the report sections) and renders the three listings that
need no measurement: `plan` (the items with their run counts and what each leaves), `check` (every item has data or an explicit
outcome) and `preflight` (the state read, the label every number will carry, the root commands that turn skipped items on).
tools/bench/suite.py calls these functions; tools/bench/suite_inventory.py writes the inventory page from the same data.

Nothing here reads a clock, starts a process or changes the host: the state is an argument.
"""
import hashlib
import os
import re
import sys
import tomllib

HERE = os.path.dirname(os.path.abspath(__file__))
BENCH = os.path.abspath(os.path.join(HERE, ".."))
ROOT = os.path.abspath(os.path.join(BENCH, "..", ".."))
MANIFEST = os.path.join(BENCH, "suite.toml")
CONFIGS = os.path.join(ROOT, "tools", "profile", "configs.toml")
sys.path.insert(0, BENCH)

import sweep as sw  # noqa: E402
from lib import runner  # noqa: E402
import plan as planner  # noqa: E402

GROUPS = ("env", "baseline", "mdp-size", "mdp-loss", "mdp-load", "mdp-scale", "mdp-recovery", "profile")
KINDS = ("build", "env", "validate", "sweep", "drift", "probe", "profile")
CHECKS = ("calibrate", "loss", "placement", "warmup", "repro", "noise", "netem")
CAPABILITIES = ("perf",)
STAGES = tuple("S%d" % i for i in range(1, 10))
FINDING = re.compile(r"^F-\d+$")

# The outcomes an item can carry in the state file, and which of them `check` accepts without a finding of its own.
RAN, FAILED, NOT_RUN_ENV, NOT_RUN_FINDING, NOT_RUN_OFF, NOT_SELECTED, PENDING, INTERRUPTED = (
    "ran", "failed", "not run (environment not confirmed)", "not run (finding)", "not run (off by default)", "not selected", "pending", "interrupted")
ACCEPTED = (RAN, NOT_RUN_ENV, NOT_RUN_FINDING, NOT_RUN_OFF, NOT_SELECTED)

# The items that are off unless asked for: an item's `switch` names the group it belongs to, and the group's flag of `run`, `plan`, `preflight` and `all` turns the whole group on.
# An item named by `--item` (or `--redo`) is on whatever its switch: an explicit selection wins; a `--group` is not an explicit selection of its items.
SWITCHES = {"validate": "--with-validate"}
# The measured constants of `[cost]` that the bound of a pass is made of (tools/bench/lib/suite_budget.py; design page section 13).
COST_KEYS = ("run_overhead_s", "process_overhead_s", "calibration_overhead_s", "restart_tail_s", "build_s", "capture_s", "probe_overhead_s", "profile_full_s", "profile_short_s")
SWITCH_WHAT = {"validate": "the harness was not validated: placement, loss, cost calibration, warm-up, reproducibility and noise were not checked by the suite"}

LABEL_RESULTS = "results"


class ManifestError(Exception):
    def __init__(self, errors):
        super().__init__("\n".join(errors))
        self.errors = errors


class Manifest:
    def __init__(self, path, raw, text):
        self.path = path
        self.raw = raw
        self.hash = hashlib.sha256(text).hexdigest()
        self.name = raw.get("name", "")
        self.retries = raw.get("retries", 1)
        self.items = raw.get("item", [])
        self.sections = raw.get("section", [])
        self.root_steps = raw.get("root_step", [])
        self.outs = raw.get("out", [])
        self.derives = raw.get("derive", [])
        self.artifacts = raw.get("artifact", [])
        self.pairs = raw.get("probe_pair", [])
        self.hypotheses = raw.get("hypothesis", [])
        self.bls = raw.get("bl", [])
        self.rule = raw.get("rule", {}).get("profile_selection", {})
        self.cost = raw.get("cost", {})     # the measured constants of the bound of a pass (tools/bench/suite_cost.py re-takes them)
        self.quick = raw.get("quick", {})   # the budget of the quick scale

    def item(self, ident):
        for i in self.items:
            if i["id"] == ident:
                return i
        raise KeyError(ident)

    def item_ids(self):
        return [i["id"] for i in self.items]

    def sweeps_of(self, item):
        return sorted({r["sweep"] for r in item.get("runs", [])})

    def sweeps_run(self, include_skipped=True):
        """{sweep name: [item ids that run it]} over every item of kind sweep (drift and noise takes included)."""
        out = {}
        for i in self.items:
            if i["kind"] != "sweep" and i["kind"] != "drift":
                continue
            if i.get("skip") and not include_skipped:
                continue
            for r in i.get("runs", []):
                out.setdefault(r["sweep"], []).append(i["id"])
        return out


def load(path=MANIFEST, root=ROOT):
    """The validated manifest; ManifestError carries every error found (not only the first)."""
    with open(path, "rb") as fh:
        text = fh.read()
    try:
        raw = tomllib.loads(text.decode("utf8"))
    except tomllib.TOMLDecodeError as e:
        raise ManifestError(["%s: %s" % (path, e)])
    m = Manifest(path, raw, text)
    errors = validate(m, root)
    if errors:
        raise ManifestError(errors)
    return m


def profile_configs(path=CONFIGS):
    with open(path, "rb") as fh:
        return tomllib.load(fh)


_SWEEPS = {}


def sweep_of(name, root=ROOT):
    key = (name, root)
    if key not in _SWEEPS:
        path = os.path.join(root, "tools", "bench", "sweeps", name + ".toml")
        try:
            _SWEEPS[key] = sw.load(path, root)
        except (sw.SweepError, OSError) as e:
            _SWEEPS[key] = e
    return _SWEEPS[key]


def selected_runs(run_entry, root=ROOT):
    """The plan's runs a `runs` entry of an item selects (the runner's --only), or None when the sweep does not load."""
    s = sweep_of(run_entry["sweep"], root)
    if isinstance(s, Exception):
        return None
    only = runner.parse_only(run_entry.get("only", []))
    return [r for r in planner.expand(s) if runner.selected(r, only)]


def _token(v):
    """The `--only value=` token of one value of a sweep (the runner's `value_matches` must take it back for that value and no other)."""
    if isinstance(v, (list, tuple)):
        return ":".join(_token(x) for x in v)
    if isinstance(v, str):
        return v
    if isinstance(v, float) and v != int(v):
        return repr(v)
    return str(int(v))


def quick_only(entry, root=ROOT):
    """The `--only` tokens of the quick form of a `runs` entry: the entry's own tokens but `value=` and `repeat=`, then ONE point and the first repeat. The point is the
    middle one (`values[len // 2]`, counting from 0) of the distinct values the entry selects, in the sweep file's order: neither the smallest nor the largest, which are the
    ends of a range and the points that break first; the entry's `quick_only` names another (a list of tokens, replacing all of these). Every variant the entry selects is
    kept at that point. ValueError when the token does not select what it should."""
    if entry.get("quick_only") is not None:
        return list(entry["quick_only"])
    got = selected_runs(entry, root) or []
    values = []
    for r in got:
        v = list(r["vary"].values())[0]
        if v not in values:
            values.append(v)
    if not values:
        return list(entry.get("only", []))
    mid = values[len(values) // 2]
    tok = _token(mid)
    hit = [v for v in values if runner.value_matches(tok, v)]
    if hit != [mid]:
        raise ValueError("%s: the token value=%s of the quick point selects %s, not only %r" % (entry["sweep"], tok, hit, mid))
    keep = [o for o in entry.get("only", []) if not o.startswith(("value=", "repeat="))]
    return keep + ["value=" + tok, "repeat=1"]


def quick_entry(entry, root=ROOT):
    """A `runs` entry as the quick scale takes it."""
    return dict(entry, only=quick_only(entry, root))


def in_quick(item):
    """Whether the quick scale takes the item: every item, but a profile job that is not in the quick selection (`quick = {}` in the manifest)."""
    return item["kind"] != "profile" or "quick" in item


def quick_command(item):
    """The command of a probe at the quick scale."""
    return item.get("quick", {}).get("command") or item["command"]


def validate(m, root=ROOT):
    errors = []
    err = errors.append
    if m.raw.get("schema") != 1:
        err("schema: 1 expected")
    ids = [i.get("id") for i in m.items]
    for dup in sorted({x for x in ids if ids.count(x) > 1}):
        err("item %s: the id is used twice" % dup)
    section_ids = {s["id"] for s in m.sections}
    step_ids = {s["id"] for s in m.root_steps}
    configs = profile_configs(os.path.join(root, "tools", "profile", "configs.toml"))
    profile_names = set()
    for i in m.items:
        where = "item %s" % i.get("id", "?")
        if not i.get("id"):
            err("an item has no id")
            continue
        if i.get("group") not in GROUPS:
            err("%s: group %r is not one of %s" % (where, i.get("group"), ", ".join(GROUPS)))
        if i.get("kind") not in KINDS:
            err("%s: kind %r is not one of %s" % (where, i.get("kind"), ", ".join(KINDS)))
            continue
        for st in i.get("stages", []):
            if st not in STAGES:
                err("%s: stage %r" % (where, st))
        for s in i.get("sections", []):
            if s not in section_ids:
                err("%s: section %r is not defined" % (where, s))
        for n in i.get("needs", []):
            if n not in step_ids and n not in CAPABILITIES:
                err("%s: needs %r is neither a root_step nor a capability" % (where, n))
        if "switch" in i and i["switch"] not in SWITCHES:
            err("%s: switch %r is not one of %s" % (where, i["switch"], ", ".join(SWITCHES)))
        if "skip" in i and not FINDING.match(i["skip"]):
            err("%s: skip names a finding id (F-nnn), not %r" % (where, i["skip"]))
        kind = i["kind"]
        if kind == "profile" and "quick" in i and not (isinstance(i["quick"].get("seconds"), (int, float)) and i["quick"]["seconds"] > 0):
            err("%s: quick = { seconds = N }: the measured seconds of one quick take (`python3 tools/bench/suite_cost.py profile JOB` takes it)" % where)
        if "quick" in i and kind not in ("profile", "probe"):
            err("%s: quick: only a profile item (it is in the quick selection) or a probe (its quick command) has this key; a sweep entry has `quick_only`" % where)
        if kind in ("sweep", "drift"):
            runs = i.get("runs")
            if not runs:
                err("%s: runs: at least one {sweep, only, dir, tag}" % where)
                continue
            for r in runs:
                got = selected_runs(r, root)
                if got is None:
                    err("%s: sweep %s does not load: %s" % (where, r.get("sweep"), sweep_of(r.get("sweep"), root)))
                elif not got:
                    err("%s: %s with only %s selects no run" % (where, r["sweep"], r.get("only", [])))
                if i.get("smoke", {}).get("only") is not None:
                    got = selected_runs(dict(r, only=i["smoke"]["only"]), root)
                    if got is not None and not got:
                        err("%s: the smoke selection %s of %s selects no run" % (where, i["smoke"]["only"], r["sweep"]))
                if got:
                    try:
                        if not selected_runs(quick_entry(r, root), root):
                            err("%s: the quick selection of %s selects no run" % (where, r["sweep"]))
                    except ValueError as e:
                        err("%s: %s" % (where, e))
                d = r.get("dir", "runs")
                if d != "runs" and not (d.startswith("noise/") or d.startswith("drift/")):
                    err("%s: dir %r is `runs`, `noise/<take>` or `drift/<which>`" % (where, d))
        elif kind == "validate":
            if i.get("check") not in CHECKS:
                err("%s: check %r is not one of %s" % (where, i.get("check"), ", ".join(CHECKS)))
        elif kind == "env":
            names = [c.get("name") for c in i.get("capture", [])]
            if not names or len(set(names)) != len(names) or not all(c.get("cmd") for c in i["capture"]):
                err("%s: capture: named commands, names unique" % where)
        elif kind == "probe":
            if not i.get("command") or not i.get("out"):
                err("%s: command and out" % where)
            if "quick" in i and not i["quick"].get("command"):
                err("%s: quick: the command of the quick form" % where)
        elif kind == "build":
            if not i.get("commands"):
                err("%s: commands" % where)
        elif kind == "profile":
            job = i.get("job")
            if job not in configs:
                err("%s: job %r is not a configuration of tools/profile/configs.toml" % (where, job))
            if not isinstance(i.get("takes"), int) or i["takes"] < 1:
                err("%s: takes: a count of 1 or more" % where)
            name = i.get("name", job)
            if name in profile_names:
                err("%s: the folder name %s is used twice" % (where, name))
            profile_names.add(name)
    # order
    kinds = [i.get("kind") for i in m.items]
    if m.items and m.items[0].get("kind") != "build":
        err("the first item is the build")
    first_sweep = next((n for n, i in enumerate(m.items) if i.get("kind") == "sweep"), len(m.items))
    last_sweep = max((n for n, i in enumerate(m.items) if i.get("kind") == "sweep"), default=-1)
    first_profile = next((n for n, i in enumerate(m.items) if i.get("kind") == "profile"), len(m.items))
    if first_profile <= last_sweep:
        err("a profile item comes before a sweep item: the profiles follow the sweeps whose limits select them")
    for n, i in enumerate(m.items):
        if i.get("id") == "drift-start" and n > first_sweep:
            err("drift-start comes after a sweep: it is the first measurement")
    for key in COST_KEYS:
        if not isinstance(m.cost.get(key), (int, float)) or m.cost[key] <= 0:
            err("[cost] %s: seconds, a number above 0 (tools/bench/suite_cost.py measures it)" % key)
    if not isinstance(m.quick.get("budget_s"), (int, float)) or m.quick["budget_s"] <= 0:
        err("[quick] budget_s: seconds the quick pass must fit in")
    if not m.items or m.items[-1].get("id") != "drift-end":
        err("the last item is drift-end")
    if "drift-start" not in ids:
        err("drift-start is missing")
    seen_main = set()
    for i in m.items:
        for r in i.get("runs", []):
            d = r.get("dir", "runs")
            if d == "runs":
                seen_main.add(r["sweep"])
            elif d.startswith("noise/") and r["sweep"] not in seen_main:
                err("item %s: %s is repeated in %s before its reference take (take A) has run" % (i["id"], r["sweep"], d))
    # the rest of the tables
    item_ids = set(ids)
    derive_ids = {d.get("id") for d in m.derives}
    for d in m.derives:
        where = "derive %s" % d.get("id", "?")
        reader = d.get("reader", "")
        if not os.path.exists(os.path.join(root, reader)) and not d.get("new"):
            err("%s: reader %s does not exist (a reader still to be written says `new = \"S12\"`)" % (where, reader))
        runs = m.sweeps_run()
        for s in d.get("sweeps", []):
            if s not in runs:
                err("%s: sweep %s is run by no item" % (where, s))
        for s in d.get("sections", []):
            if s not in section_ids:
                err("%s: section %r is not defined" % (where, s))
        for st in d.get("stages", []):
            if st not in STAGES:
                err("%s: stage %r" % (where, st))
    if len(derive_ids) != len(m.derives):
        err("derive ids are not unique")
    for a in m.artifacts:
        for p in a.get("producer", []):
            if p not in item_ids and p not in derive_ids:
                err("artifact %s: producer %s is no item or derive" % (a.get("file"), p))
    names = {i.get("name", i.get("job")) for i in m.items if i.get("kind") == "profile"}
    for p in m.pairs:
        for k in ("base", "probe"):
            if p.get(k) not in names:
                err("probe_pair %s/%s: %s is the folder name of no profile item" % (p.get("base"), p.get("probe"), p.get(k)))
    for h in m.hypotheses:
        for x in h.get("items", []) + h.get("not_tested_without", []):
            if x not in item_ids:
                err("hypothesis %s: item %s does not exist" % (h.get("id"), x))
    for b in m.bls:
        for x in b.get("produced_by", []):
            if x not in item_ids and x not in derive_ids:
                err("bl %s: %s is no item or derive" % (b.get("id"), x))
    for o in m.outs:
        for n in o.get("needs", []):
            if n not in step_ids:
                err("out %s: needs %s" % (o.get("id"), n))
    for rs in m.rule.get("sweeps", []):
        if rs not in m.sweeps_run():
            err("rule.profile_selection: sweep %s is run by no item" % rs)
    for kind in ("section", "root_step", "out"):
        idl = [x.get("id") for x in m.raw.get(kind, [])]
        for dup in sorted({x for x in idl if idl.count(x) > 1}):
            err("%s %s: the id is used twice" % (kind, dup))
    return errors


# ------------------------------------------------------------------------------------------------------ coverage of the sweeps

def coverage_problems(m, root=ROOT):
    """What the manifest leaves out of the sweep files: a `ready` sweep that no item runs and no `out` entry excludes; a sweep that
    needs the owner's environment and has no item. (The gate test of the collection stage calls this.)"""
    problems = []
    runs = m.sweeps_run()
    d = os.path.join(root, "tools", "bench", "sweeps")
    for f in sorted(os.listdir(d)):
        if not f.endswith(".toml") or f == "matrix.toml":
            continue
        name = f[:-5]
        s = sweep_of(name, root)
        if isinstance(s, Exception):
            problems.append("sweep file %s does not load: %s" % (name, s))
            continue
        if name not in runs:
            problems.append("sweep %s (%s) is in no item" % (name, s.status))
        elif s.status == "ready":
            ran = [i for i in runs[name] if not m.item(i).get("skip") and not m.item(i).get("needs")]
            if not ran:
                problems.append("sweep %s is ready and every item that names it is skipped or needs the owner" % name)
        elif s.status == "needs_owner_hardware":
            if not all(m.item(i).get("needs") for i in runs[name]):
                problems.append("sweep %s needs the owner's hardware and an item runs it without `needs`" % name)
    # every variant of every ready sweep is taken by some item, or is in a skipped item (F-...)
    for name, ids in sorted(runs.items()):
        s = sweep_of(name, root)
        if isinstance(s, Exception) or s.status != "ready":
            continue
        taken = set()
        for i in ids:
            for r in m.item(i).get("runs", []):
                if r.get("dir", "runs") != "runs":
                    continue
                for run in selected_runs(r, root) or []:
                    taken.add((run["variant"], str(run["vary"])))
        want = {(v, str(r["vary"])) for r in planner.expand(s) for v in [r["variant"]]}
        for v, value in sorted(want - taken):
            problems.append("sweep %s: variant/point %s %s is taken by no item" % (name, v, value))
    return problems


# ------------------------------------------------------------------------------------------------------------ commands, counts

PLACEHOLDER_DATA = "<DATA>"


SCALES = ("full", "quick")


def run_count(m, item, variants=None, root=ROOT, smoke=False, scale="full"):
    """Runs a sweep or drift item would start (sweep runs: points x variants x repeats of the selection; under the smoke profile
    the item's smoke selection; at the quick scale one point of each entry, its first repeat: `quick_only`)."""
    n = 0
    for r in item.get("runs", []):
        if smoke and item.get("smoke", {}).get("only") is not None:
            r = dict(r, only=item["smoke"]["only"])
        got = selected_runs(quick_entry(r, root) if scale == "quick" else r, root) or []
        if variants:
            got = [x for x in got if x["variant"] in variants]
        n += len(got)
    return n


def quick_form(item):
    """How an item is shortened at the quick scale, as (key, text): `quick` the runner's quick override (sweeps and drift guards), `windows` the profile
    tool's short windows (profile jobs), `none` an item with no short form, which runs as the full profile runs it (validation checks, the probe),
    `-` an item with nothing to shorten (the build, the environment captures)."""
    kind = item["kind"]
    if kind in ("sweep", "drift"):
        return "quick", "quick (one point, %g s, %g s warm-up, %d repeat)" % (runner.QUICK["duration_s"], runner.QUICK["warmup_s"], runner.QUICK["repeats"])
    if kind == "profile":
        return "windows", "short windows (profile.py --smoke: 1 s), one take"
    if kind == "probe":
        return ("windows", "the probe's quick command") if "quick" in item else ("none", "not shortened (no short form)")
    if kind == "validate":
        return "none", "not shortened (no short form)"
    return "-", ""

def command_lines(item, data=PLACEHOLDER_DATA, smoke=False, scale="full"):
    kind = item["kind"]
    if kind == "build":
        return list(item["commands"])
    if kind == "env":
        return ["(%s) > %s/env/%s.txt" % (c["cmd"], data, c["name"]) for c in item["capture"]]
    if kind == "validate":
        return ["python3 tools/bench/validate/validate.py %s --runs-dir %s/validate/runs --out %s/validate" % (item["check"], data, data)]
    if kind in ("sweep", "drift"):
        out = []
        for r in item["runs"]:
            only = list(r.get("only", []))
            if smoke and item.get("smoke", {}).get("only") is not None:
                only = list(item["smoke"]["only"])
            elif scale == "quick":
                only = quick_only(r)
            line = "python3 tools/bench/run.py %s" % r["sweep"]
            for o in only:
                line += " --only %s" % o
            line += " --runs-dir %s/%s" % (data, r.get("dir", "runs"))
            if r.get("tag"):
                line += " --tag %s" % r["tag"]
            if scale == "quick":
                line += " --quick"
            out.append(line)
        return out
    if kind == "probe":
        return [" ".join(quick_command(item) if scale == "quick" else item["command"]) + " > %s/%s" % (data, item["out"])]
    if kind == "profile":
        name = item.get("name", item["job"])
        base = "python3 tools/profile/profile.py run %s" % item["job"]
        takes = 1 if scale == "quick" else item["takes"]
        short = " --no-allocs --no-syscalls --record-seconds 2"
        cpus = " --cpus %s" % item["cpus"] if item.get("cpus") else ""
        lines = []
        for t in range(1, takes + 1):
            suffix = "" if t == 1 else ".r%d" % t
            lines.append("%s --out %s/profiles/%s%s --force%s%s%s" % (base, data, name, suffix, short if (t > 1 or item.get("short")) else "", cpus, " --smoke" if scale == "quick" else ""))
        return lines
    return []


def retake_command(item, scale="full"):
    """The command that takes a not-run item once its need is met (what `check` and the report print)."""
    return command_lines(item, scale=scale)[0] if item["kind"] in ("sweep", "drift", "profile") else ""


def leaves(item):
    kind = item["kind"]
    if kind == "build":
        return "build/bench-release, build/bench-release-g, build/alloc; build ids in suite.json"
    if kind == "env":
        return "env/*.txt (%d captures)" % len(item["capture"])
    if kind == "validate":
        return "validate/%s.txt, validate/runs/" % item["check"]
    if kind in ("sweep", "drift"):
        dirs = sorted({r.get("dir", "runs") for r in item["runs"]})
        return ", ".join("%s/<sweep>/<run>/" % d for d in dirs)
    if kind == "probe":
        return item["out"]
    if kind == "profile":
        name = item.get("name", item["job"])
        return "profiles/%s/ (raw/, summary.txt, profile.json%s)" % (name, ", .r2 .r3" if item["takes"] == 3 else "")
    return ""


def count_text(m, item, variants=None, smoke=False, scale="full"):
    kind = item["kind"]
    if kind in ("sweep", "drift"):
        return "runs %d" % run_count(m, item, variants, smoke=smoke, scale=scale)
    if kind == "profile":
        return "takes %d" % (1 if scale == "quick" else item["takes"])
    if kind == "env":
        return "captures %d" % len(item["capture"])
    if kind == "build":
        return "builds %d" % len(item["commands"])
    return "-"


# ------------------------------------------------------------------------------------------------------------------ the state

def label_of(state):
    """The label every number of a run carries: `results` only on mains power, in the performance profile with the performance
    governor; otherwise `orientation only, ...` with the state (the host is read, never changed)."""
    if state["ac"] and state["profile"] == "performance" and state["governor"] == "performance":
        return LABEL_RESULTS
    bits = ["profile=%s" % state["profile"], "governor=%s" % state["governor"]]
    if not state["ac"]:
        bits.append("on battery")
    return "orientation only, " + ", ".join(bits)


LABEL_QUICK = "QUICK SCALE: not results"
LABEL_SMOKE = "SMOKE: not results"


def label_parallel(jobs):
    return "PARALLEL x%d: not results" % jobs


def with_parallel(label, jobs):
    """The label of a run with `jobs` items at once (never results): `PARALLEL xN: not results` goes next to the `QUICK SCALE` or `SMOKE` words that every parallel run
    carries, before the host's own label."""
    if jobs <= 1:
        return label
    for lead in (LABEL_QUICK, LABEL_SMOKE):
        if label == lead or label.startswith(lead + "; "):
            return lead + "; " + label_parallel(jobs) + label[len(lead):]
    return label_parallel(jobs) + ("" if label == LABEL_RESULTS else "; " + label)


def label_for_scale(base, scale):
    """The label of every number of a run at the quick scale: `QUICK SCALE: not results; <the host's label>` (just the first words when the host would give results)."""
    if scale != "quick":
        return base
    return LABEL_QUICK + ("" if base == LABEL_RESULTS else "; " + base)


def is_off(item, switches=(), explicit=()):
    """True when an item is off in this run: it has a `switch` that is not turned on and it was not named (`--item`, `--redo`)."""
    return bool(item.get("switch")) and item["switch"] not in switches and item["id"] not in explicit


def item_status(m, item, state, profile="full", variants=None, switches=(), explicit=(), scale="full"):
    """What the suite would do with an item on this host: (outcome class, text). `state["ready"]` maps a root step or capability to
    True, or to False; a missing key counts as not ready (a state that cannot be read is not confirmed). `switches` are the groups turned on
    (`--with-validate`), `explicit` the ids the owner named: an item of a group that is off is `not run (off by default: FLAG)` unless it is named."""
    if profile == "smoke" and "smoke" not in item:
        return NOT_SELECTED, "not selected (smoke)"
    if scale == "quick" and not in_quick(item) and item["id"] not in explicit:
        return NOT_SELECTED, "not selected (quick)"
    if variants and item["kind"] in ("sweep", "drift") and run_count(m, item, variants) == 0:
        return NOT_SELECTED, "not selected (variants)"
    if is_off(item, switches, explicit):
        return NOT_RUN_OFF, "not run (off by default: %s)" % SWITCHES[item["switch"]]
    if item.get("skip"):
        return NOT_RUN_FINDING, "not run (finding %s)" % item["skip"]
    missing = [n for n in item.get("needs", []) if not state["ready"].get(n)]
    if missing:
        return NOT_RUN_ENV, "not run (environment not confirmed: %s)" % ", ".join(missing)
    return RAN, "run"


def select(m, groups=None, ids=None):
    out = []
    for i in m.items:
        if groups and i["group"] not in groups:
            continue
        if ids and i["id"] not in ids:
            continue
        out.append(i)
    return out


def _table(rows, header):
    widths = [max(len(str(r[c])) for r in [header] + rows) for c in range(len(header))]
    out = []
    for r in [header] + rows:
        out.append("  ".join(str(c).ljust(w) for c, w in zip(r, widths)).rstrip())
    return out


def root_commands_for(m, items, state):
    """The root steps that would turn not-ready items on, each with the items it would enable (in plan order)."""
    steps = {}
    for i in items:
        for n in i.get("needs", []):
            if not state["ready"].get(n):
                steps.setdefault(n, []).append(i["id"])
    out = []
    for s in m.root_steps:
        if s["id"] in steps:
            out.append((s, steps[s["id"]]))
    return out


def format_plan(m, state, groups=None, ids=None, profile="full", variants=None, scale="full", jobs=1, pool=None, reserved=None, own_original_build=False, switches=()):
    """The text of `plan`: the ordered items with their run counts and what each would leave; no times. At the quick scale `would` says how each item is
    shortened (or that it has no short form and runs as the full profile runs it)."""
    items = select(m, groups, ids)
    rows = []
    totals = {RAN: 0, NOT_RUN_ENV: 0, NOT_RUN_FINDING: 0, NOT_RUN_OFF: 0, NOT_SELECTED: 0}
    explicit = ids or ()
    runs_total = 0
    sched = None
    if jobs > 1:  # the lanes and what waits for what, for the items that would run (the table gains two columns)
        from lib import suite_schedule
        running = [i for i in items if item_status(m, i, state, profile, variants, switches, explicit, scale)[0] == RAN]
        sched = suite_schedule.make(running, jobs, pool or [], reserved, own_original_build)
    for i in items:
        cls, text = item_status(m, i, state, profile, variants, switches, explicit, scale)
        totals[cls] += 1
        smoke = profile == "smoke"
        if cls == RAN and i["kind"] in ("sweep", "drift"):
            runs_total += run_count(m, i, variants, smoke=smoke, scale=scale)
        if cls == RAN and scale == "quick":
            form = quick_form(i)
            text = "run, " + (form[0] if form[0] in ("quick", "windows") else "not shortened" if form[0] == "none" else "nothing to shorten")
        row = (m.items.index(i) + 1, i["id"], i["group"], count_text(m, i, variants, smoke=smoke, scale=scale), text)
        if sched and not sched["refused"]:
            if cls == RAN:
                info = sched["info"][i["id"]]
                row += ("alone: " + info["alone"] if info["alone"] else "lane (%s%s)" % ("every core" if info["need"] >= suite_schedule.EVERYTHING else "%d cores" % info["need"], ", shared" if info["over"] else ""),
                        suite_schedule.waits_text(i, {k: v["after"] for k, v in sched["info"].items()}, {k: v["alone"] for k, v in sched["info"].items()}))
            else:
                row += ("-", "-")
        rows.append(row + (leaves(i),))
    head = ["suite %s  manifest %s  profile %s%s%s%s" % (m.name, m.hash[:12], profile, "  scale quick" if scale == "quick" else "", "  jobs %d" % jobs if jobs > 1 else "",
                                                          "  variants %s" % ",".join(variants) if variants else ""),
            "label: %s" % with_parallel(label_for_scale(label_of(state), scale), jobs), ""]
    cols = ("no", "item", "group", "count", "would") + (("lane", "after") if sched and not sched["refused"] else ()) + ("leaves (under <DATA>)",)
    body = _table([tuple(str(c) for c in r) for r in rows], cols)
    from lib import suite_budget
    running = [i for i in items if item_status(m, i, state, profile, variants, switches, explicit, scale)[0] == RAN]
    bound = suite_budget.lines(m, running, variants, scale, jobs, pool, reserved, own_original_build) if profile != "smoke" else []
    foot = ["", "%d items: %d to run (%d sweep runs), %d not run (environment not confirmed), %d not run (finding), %d not run (off by default), %d not selected" % (
        len(items), totals[RAN], runs_total, totals[NOT_RUN_ENV], totals[NOT_RUN_FINDING], totals[NOT_RUN_OFF], totals[NOT_SELECTED])]
    off = sorted({i["switch"] for i in items if item_status(m, i, state, profile, variants, switches, explicit, scale)[0] == NOT_RUN_OFF})
    for sw in off:
        n = sum(1 for i in items if i.get("switch") == sw and item_status(m, i, state, profile, variants, switches, explicit, scale)[0] == NOT_RUN_OFF)
        foot.append("off by default: %d `%s` items are recorded `not run (off by default: %s)`; %s takes them (an item named with --item runs whatever its group)" % (
            n, sw, SWITCHES[sw], SWITCHES[sw]))
    if scale == "quick":
        notin = [i["id"] for i in items if not in_quick(i) and item_status(m, i, state, profile, variants, switches, explicit, scale)[0] == NOT_SELECTED]
        foot += ["quick scale, not results: every sweep item the full profile runs is run, in the same order, each at ONE point (the middle value of what it selects, every variant of it) and its "
                 "first repeat, with the runner's quick override (%g s of load with the warm-up inside, %g s warm-up, %d repeat); a profile job takes one take with the profile tool's short "
                 "windows, and only %d of the %d jobs are in the quick selection (%s are not taken); `would` says how each item is shortened: quick = the runner's quick override; "
                 "windows = the profile tool's short windows or the probe's quick command; not shortened = no short form, run as the full profile runs it; nothing to shorten = no window (build, captures)." % (
                     runner.QUICK["duration_s"], runner.QUICK["warmup_s"], runner.QUICK["repeats"], sum(1 for i in items if i["kind"] == "profile" and in_quick(i)),
                     sum(1 for i in items if i["kind"] == "profile"), "the %d what-ifs and other points" % len(notin) if notin else "none"),
                 "the noise bound is not derived from quick takes (the report says so)"]
    foot += bound
    if sched:
        from lib import suite_schedule
        foot += suite_schedule.foot_lines(sched)
        foot.append("parallel numbers are never results: items that run at the same time share the caches, the loopback, the memory bandwidth and the power budget "
                    "(every run of a lane is flagged parallel_override; a neighbour flag does not set a run aside in a lane)")
    rc = root_commands_for(m, [i for i in items if item_status(m, i, state, profile, variants, switches, explicit, scale)[0] == NOT_RUN_ENV], state)
    if rc:
        foot.append("root commands that would turn the skipped items on (the suite never runs them):")
        for s, enabled in rc:
            foot.append("  %s  [%s]  enables %d item%s" % (" ; ".join(s["commands"]), ", ".join(s["ledger"]), len(enabled), "" if len(enabled) == 1 else "s"))
    return "\n".join(head + body + foot) + "\n"


# ---------------------------------------------------------------------------------------------------------------------- check

def check_state(m, suite, files=None, items=None):
    """The problems of a data directory's state against the manifest. `suite` is the parsed suite.json: {"manifest_hash", "profile",
    "items": {id: {"outcome", "attempts", "exit", "runs"}}}; `files` (optional) maps an item id to the data paths that must exist
    (the caller lists them: this function reads no file). Returns (rows, problems): a row per item of the manifest, the problems
    (each starts with its class: MANIFEST, FAILED, GAP, DATA) that make `check` fail."""
    problems = []
    rows = []
    if suite.get("manifest_hash") != m.hash:
        problems.append("MANIFEST the data directory was taken with manifest %s, the manifest is %s" % ((suite.get("manifest_hash") or "?")[:12], m.hash[:12]))
    states = suite.get("items", {})
    for i in (items if items is not None else m.items):
        st = states.get(i["id"])
        if st is None:
            rows.append((i["id"], PENDING, "", ""))
            if suite.get("profile") == "smoke" and "smoke" not in i:
                rows[-1] = (i["id"], NOT_SELECTED + " (smoke)", "", "")
            else:
                problems.append("GAP %s: no outcome recorded (the suite did not reach it)" % i["id"])
            continue
        outcome = st["outcome"]
        if outcome == FAILED:
            problems.append("FAILED %s: exit %s after %s attempt%s" % (i["id"], st.get("exit"), st.get("attempts", 1), "" if st.get("attempts", 1) == 1 else "s"))
            rows.append((i["id"], "failed (exit %s, attempts %s)" % (st.get("exit"), st.get("attempts", 1)), "", ""))
            continue
        if outcome == RAN:
            missing = [p for p in (files or {}).get(i["id"], []) if p is not None and not p[1]]
            for p in missing:
                problems.append("DATA %s: ran, but %s is missing" % (i["id"], p[0]))
            rows.append((i["id"], "ran", str(st.get("runs", "")) if st.get("runs") is not None else "", ""))
        elif outcome in (NOT_RUN_ENV, NOT_RUN_FINDING):
            rows.append((i["id"], st.get("text", outcome), "", retake_command(i, suite.get("scale", "full"))))
        elif outcome == NOT_RUN_OFF:
            rows.append((i["id"], st.get("text", outcome), "", ""))   # one line under the table says how they are taken, not one per item
        elif outcome == NOT_SELECTED:
            rows.append((i["id"], "not selected", "", ""))
        elif outcome == INTERRUPTED:
            problems.append("GAP %s: interrupted while it ran (run --resume takes it again)" % i["id"])
            rows.append((i["id"], INTERRUPTED, "", ""))
        else:
            problems.append("GAP %s: outcome %r is not one of ran, failed, not run, not selected" % (i["id"], outcome))
            rows.append((i["id"], outcome, "", ""))
    if items is None:
        for stray in sorted(set(states) - set(m.item_ids())):
            problems.append("MANIFEST %s: an outcome for an item the manifest does not have" % stray)
    return rows, problems


def _category(outcome):
    if outcome.startswith("not run (environment"):
        return "not run (environment)"
    if outcome.startswith("not run (finding"):
        return "not run (finding)"
    if outcome.startswith("not run (off by default"):
        return "not run (off by default)"
    return outcome.split(" (")[0]


def format_check(m, suite, label, data_name, files=None, annotation_problems=(), groups=None):
    rows, problems = check_state(m, suite, files, select(m, groups) if groups else None)
    problems = list(problems) + list(annotation_problems)
    head = ["check %s  manifest %s%s  profile %s%s  label: %s" % (
        data_name, m.hash[:12], " (matches)" if suite.get("manifest_hash") == m.hash else " (DIFFERS)", suite.get("profile", "full"),
        ("  scale quick" if suite.get("scale") == "quick" else "") + ("  jobs %d" % suite["jobs"] if suite.get("jobs", 1) > 1 else ""), label), ""]
    body = _table([(r[0], r[1], r[2]) for r in rows], ("item", "outcome", "runs"))
    counts = {}
    for r in rows:
        counts[_category(r[1])] = counts.get(_category(r[1]), 0) + 1
    foot = [""]
    notrun = [r for r in rows if r[1].startswith("not run") and r[3]]
    if notrun:
        foot.append("not run, with the command that takes it:")
        for r in notrun:
            foot.append("  %s: %s" % (r[0], r[3]))
        foot.append("")
    off = sorted({sw for i in (select(m, groups) if groups else m.items) for sw in [i.get("switch")] if sw and any(
        r[0] == i["id"] and r[1].startswith("not run (off by default") for r in rows)})
    for sw in off:
        names = [r[0] for r in rows if r[1].startswith("not run (off by default") and m.item(r[0]).get("switch") == sw]
        foot.append("off by default (%s): %s" % (SWITCHES[sw], ", ".join(names)))
        foot.append("  %s; take them in this directory with `run --resume %s %s`" % (SWITCH_WHAT[sw], data_name, SWITCHES[sw]))
        foot.append("")
    if problems:
        foot.append("problems:")
        foot += ["  " + p for p in problems]
    foot.append("%d items: %s" % (len(rows), ", ".join("%d %s" % (n, k) for k, n in sorted(counts.items()))))
    foot.append("check: %s" % ("FAIL, exit 1" if problems else "ok, exit 0"))
    return "\n".join(head + body + foot) + "\n", (1 if problems else 0)


# -------------------------------------------------------------------------------------------------------------------- preflight

def format_preflight(m, state, items=None):
    """The text of `preflight`: the state that was read, the label, what it means for each need, the root commands."""
    items = items if items is not None else m.items
    lines = ["preflight (read only: nothing was changed)", ""]
    lines += _table([
        ("mains power", "yes" if state["ac"] else "no"),
        ("platform profile", state["profile"]),
        ("governor (pinned CPUs)", state["governor"]),
        ("turbo", state["turbo"]),
        ("load average (1 min)", "%.2f" % state["load1"]),
        ("free disk under runs/ (GiB)", "%d" % state["disk_free_gib"]),
        ("kernel.perf_event_paranoid", str(state["perf_event_paranoid"])),
        ("build", state["build"]),
        ("tree", state["tree"]),
    ], ("what", "read"))
    lines += ["", "label of every number of this run: %s" % label_of(state), ""]
    needs = []
    for i in items:
        for n in i.get("needs", []):
            if n not in needs:
                needs.append(n)
    ready = [(n, "ready" if state["ready"].get(n) else "not confirmed") for n in needs]
    lines += _table(ready, ("need", "state"))
    lines.append("")
    rc = root_commands_for(m, items, state)
    if state["profile"] != "performance" or state["governor"] != "performance":
        gov = next(s for s in m.root_steps if s["id"] == "governor")
        rc = [(gov, [])] + [r for r in rc if r[0]["id"] != "governor"]
    if rc:
        lines.append("root commands that turn skipped items on (given, never run by the suite):")
        for s, enabled in rc:
            lines.append("  %s   [%s] %s" % (" ; ".join(s["commands"]), ", ".join(s["ledger"]), s["enables"]))
    return "\n".join(lines) + "\n"


# The canned state of the worked examples: a host in the balanced profile on mains power with the namespaces absent.
EXAMPLE_STATE = {
    "ac": True, "profile": "balanced", "governor": "powersave", "turbo": "on", "load1": 0.13, "disk_free_gib": 775,
    "perf_event_paranoid": 2, "build": "unoptimized 5ad1091fd181 (release O3, GCC)", "tree": "clean",
    "ready": {"perf": True},
}
EXAMPLE_NAME = "runs/suite-unoptimized-5ad1091fd181-1"


def example_suite(m):
    """The suite.json of a finished run on the host above in which `loss_wide` failed twice: every other item has the outcome the host
    gives it. The data of `check`'s worked example (a real run's file has more per item: clock readings, the load seen, the log)."""
    items = {}
    for i in m.items:
        cls, text = item_status(m, i, EXAMPLE_STATE)
        if cls == RAN:
            items[i["id"]] = {"outcome": RAN, "attempts": 1, "runs": run_count(m, i) if i["kind"] in ("sweep", "drift") else None}
        else:
            items[i["id"]] = {"outcome": cls, "text": text}
    items["loss_wide"] = {"outcome": FAILED, "attempts": 2, "exit": 1}
    return {"manifest_hash": m.hash, "profile": "full", "items": items}
