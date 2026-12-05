#!/usr/bin/env python3
"""suite_inventory.py: the inventory of the benchmark suite, and the checks that hold it against what the baseline stages produced.

    tools/bench/suite_inventory.py            write plans/m0-poc/p4-baseline/suite-inventory.md and the generated blocks of suite-design.md
    tools/bench/suite_inventory.py --check    fail if a file is not what the inputs give, or if a check below fails

Inputs: the manifest (tools/bench/suite.toml), the sweep files (tools/bench/sweeps), the profile configurations
(tools/profile/configs.toml), the committed results (results/: the files of the report, the folders of results/profiles and results/suite), the report
of the manual baseline (its table of numbers to compare) and the stage pages (the commands they name). Checks (each failure is a line):

  * the manifest is valid (suite_manifest.validate) and covers the sweep files (coverage_problems): a ready sweep in no item, a sweep
    that needs the owner's environment without `needs`, a variant or point of a ready sweep that no item takes
  * every file of results/ (the list the report wrote and what is on disk) has a producer: the table of a sweep is made by the items
    that run it, a plot too, the other files by their [[artifact]] entry; no producer, no table
  * results/suite/<name>/ (a suite run the owner keeps: suite.json, preflight.txt, report/) is not a file of the report; it must hold suite.json and report/report.md
  * every folder of results/profiles is a profile item's take (`<name>`, `<name>.rN`) or is named by an [[out]] entry (the scratch
    build probe), and the number of takes of an item equals the folders there are
  * every configuration of tools/profile/configs.toml has an item
  * every number of the baseline report (BL-n) has a producer: the sweeps and jobs its command names are items, the readers it names
    are derive entries over those sweeps
  * every sweep or job a stage page runs by command has an item; every (reader, sweep) a stage page names has a derive entry
  * every sweep the report lists as not run has an item that needs the owner's environment or is skipped for a finding
  * every stage S1 .. S9 has items

The page it writes is the table of items (stage, command, needs, data left, table, report section), what is out of the suite, the
derived tables, the profile jobs, the map of results/ to producers and the map of the report's numbers to producers.
"""
import argparse
import glob
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, HERE)
from lib import suite_manifest as sm, suite_schedule  # noqa: E402

PAGES = os.path.join(ROOT, "plans", "m0-poc", "p4-baseline")
INVENTORY = os.path.join(PAGES, "suite-inventory.md")
DESIGN = os.path.join(PAGES, "suite-design.md")
REPORT = os.path.join(PAGES, "report.md")
RESULTS = os.path.join(ROOT, "results")
READERS = ("ceilings", "extras", "stalls", "overload", "scaling", "recovery", "unfinished", "noise", "report", "eviction_probe")
TICK = re.compile(r"`([^`]*)`")


def read(path):
    with open(path, encoding="utf8") as fh:
        return fh.read()


# ----------------------------------------------------------------------------------------------------------------- inputs

def sweep_names():
    d = os.path.join(ROOT, "tools", "bench", "sweeps")
    return sorted(f[:-5] for f in os.listdir(d) if f.endswith(".toml") and f != "matrix.toml")


SUITE_RUNS = "suite"  # results/suite/<data directory name>/: suite runs kept by the owner (suite.json, preflight.txt, report/); not files of the manual baseline's report
SECOND_BUILD = "p4a"  # results/p4a/: two builds side by side (the reports of two runs folders, one per build id); not files of the manual baseline's report


def suite_run_folders(results=RESULTS):
    d = os.path.join(results, SUITE_RUNS)
    return sorted(os.listdir(d)) if os.path.isdir(d) else []


def results_files(results=RESULTS):
    """Every file of results/ outside profiles/, suite/ and p4a/: the report's own list and what is on disk, relative to results/."""
    on_disk = set()
    for dirpath, dirs, files in os.walk(results):
        rel = os.path.relpath(dirpath, results)
        apart = ("profiles", SUITE_RUNS, SECOND_BUILD)
        if rel in apart or rel.startswith(tuple(a + os.sep for a in apart)):
            dirs[:] = []
            continue
        for f in files:
            on_disk.add(os.path.normpath(os.path.join(rel, f)))
    listed = set()
    lst = os.path.join(results, "report-files.txt")
    if os.path.exists(lst):
        listed = {l.strip() for l in read(lst).splitlines() if l.strip()}
    return sorted(on_disk | listed)


def profile_folders(results=RESULTS):
    d = os.path.join(results, "profiles")
    return sorted(os.listdir(d)) if os.path.isdir(d) else []


def split_file(rel, sweeps):
    """(sweep, kind) of a file of the report, or None: `reqresp_loss.runs.csv`, `plots/reqresp_loss.cpu.svg`."""
    base = os.path.basename(rel)
    d = os.path.dirname(rel)
    if d == "plots":
        m = re.match(r"^(.*)\.(throughput|latency|cpu|loss|rtt)\.(plot\.json|svg)$", base)
        if m and m.group(1) in sweeps:
            return m.group(1), "plot"
        return None
    if d:
        return None
    for suffix in (".runs.csv", ".compare.csv", ".csv", ".md"):
        if base.endswith(suffix) and base[: -len(suffix)] in sweeps:
            return base[: -len(suffix)], "table"
    return None


def parse_profile_folder(name):
    """(base name, take, probe) of a folder of results/profiles: `oneway_cores4.r2` is take 2 of `oneway_cores4`;
    `reqresp_open1.sleep20us.r1` is a take of a scratch-build probe of `reqresp_open1`."""
    m = re.match(r"^(.*)\.sleep20us\.r(\d+)$", name)
    if m:
        return m.group(1), int(m.group(2)), "sleep20us"
    m = re.match(r"^(.*)\.r(\d+)$", name)
    if m:
        return m.group(1), int(m.group(2)), None
    return name, 1, None


def baseline_rows(report=REPORT):
    """[(id, quantity, command cell)] of the table of numbers to compare in the baseline report."""
    rows = []
    if not os.path.exists(report):
        return rows
    for line in read(report).splitlines():
        m = re.match(r"^\| (BL-\d+) \| (.*?) \| (.*?) \| (.*?) \| (.*) \| (.*?) \|$", line)
        if m:
            cmd = m.group(5)
            if cmd.strip().lower() == "same":  # the row says "same": the command of the row before it
                cmd = rows[-1][2] if rows else ""
            rows.append((m.group(1), m.group(2), cmd))
    return rows


def not_run_sweeps(report=REPORT):
    """The sweeps of the report's table of what was not run for the environment (first column)."""
    out = []
    if not os.path.exists(report):
        return out
    text = read(report)
    a = text.find("## 7.")
    b = text.find("Not run for another reason")
    for line in text[a:b].splitlines():
        if line.startswith("| `"):
            first = line.split("|")[1]
            out += TICK.findall(first)
    return out


def stage_commands(pages=PAGES):
    """(page, sweeps run by command, jobs run by command, (reader, sweep) pairs) of the stage pages S1 .. S9."""
    sweeps = set(sweep_names())
    runs, jobs, pairs = set(), set(), set()
    for f in sorted(glob.glob(os.path.join(pages, "s[1-9]-results.md"))) + [os.path.join(ROOT, "results", "env.md")]:
        for line in read(f).splitlines():
            for cmd in re.findall(r"python3 (tools/[a-z_/]+\.py)([^`]*)", line):
                script, rest = cmd
                words = re.findall(r"[A-Za-z0-9_.:\-/]+", rest)
                if script == "tools/bench/run.py":
                    for w in words:
                        if w in sweeps:
                            runs.add(w)
                elif script == "tools/profile/profile.py":
                    if "run" in words:
                        k = words.index("run")
                        if k + 1 < len(words):
                            jobs.add(words[k + 1])
                else:
                    name = os.path.basename(script)[:-3]
                    if name in READERS:
                        head = re.split(r"\s--|;|#", rest)[0]
                        for w in re.findall(r"[A-Za-z0-9_]+", head):
                            if w in sweeps:
                                pairs.add((name, w))
    return runs, jobs, pairs


# ------------------------------------------------------------------------------------------------------------------ checks

def producers_of_sweep(m, sweep):
    return [i["id"] for i in m.items if i["kind"] in ("sweep",) and any(r["sweep"] == sweep and r.get("dir", "runs") == "runs" for r in i["runs"])]


def check_all(m, root=ROOT, results=RESULTS, report=REPORT, pages=PAGES):
    problems = list(sm.coverage_problems(m, root))
    sweeps = set(sweep_names())
    artifacts = {a["file"]: a for a in m.artifacts}
    # the files of results/
    for rel in results_files(results):
        base = os.path.basename(rel)
        sp = split_file(rel, sweeps)
        if sp:
            if not producers_of_sweep(m, sp[0]):
                problems.append("results/%s: no item runs the sweep %s (a table without a producer)" % (rel, sp[0]))
        elif rel not in artifacts:
            problems.append("results/%s: no producer (neither a sweep's table nor an [[artifact]] of the manifest)" % rel)
    for f in artifacts:
        if f not in results_files(results):
            problems.append("artifact %s: not a file of results/" % f)
    # the suite runs kept in results/suite/: each folder is a run's record (`compare` reads suite.json and report/)
    for name in suite_run_folders(results):
        run = os.path.join(results, SUITE_RUNS, name)
        for need in ("suite.json", os.path.join("report", "report.md")):
            if not os.path.isfile(os.path.join(run, need)):
                problems.append("results/%s/%s: not a suite run kept here (no %s)" % (SUITE_RUNS, name, need))
    # the profile folders
    profile_items = {i.get("name", i["job"]): i for i in m.items if i["kind"] == "profile"}
    takes = {}
    out_text = " ".join(o.get("command", "") + o.get("reason", "") for o in m.outs)
    for name in profile_folders(results):
        base, take, probe = parse_profile_folder(name)
        if probe == "sleep20us":
            if "sleep" not in out_text and "20us" not in out_text:
                problems.append("results/profiles/%s: the scratch-build probe is in no [[out]] entry" % name)
            continue
        if base not in profile_items:
            problems.append("results/profiles/%s: no profile item (a folder without a producer)" % name)
            continue
        takes.setdefault(base, set()).add(take)
    for base, i in profile_items.items():
        have = takes.get(base, set())
        if have and have != set(range(1, i["takes"] + 1)):
            problems.append("profile item %s: takes %d, the folders of results/profiles are takes %s" % (i["id"], i["takes"], sorted(have)))
    configs = sm.profile_configs()
    used = {i["job"] for i in m.items if i["kind"] == "profile"}
    for job in configs:
        if job not in used:
            problems.append("tools/profile/configs.toml: the configuration %s has no item" % job)
    # the numbers of the baseline report
    jobs = set(configs)
    bl_extra = {b["id"]: b["produced_by"] for b in m.bls}
    derive_by_reader = {}
    for d in m.derives:
        derive_by_reader.setdefault(os.path.basename(d["reader"])[:-3], []).append(d)
    for bid, quantity, cmd in baseline_rows(report):
        found = list(bl_extra.get(bid, []))
        for tok in TICK.findall(cmd):
            for w in re.findall(r"[A-Za-z0-9_]+(?:\.py)?", tok):
                if w in sweeps:
                    ps = producers_of_sweep(m, w)
                    if ps:
                        found += ps
                    else:
                        problems.append("%s: the sweep %s of its command is run by no item" % (bid, w))
                elif w in jobs:
                    if w in used:
                        found += ["profile-" + w]
                    else:
                        problems.append("%s: the job %s of its command has no item" % (bid, w))
        if not found:
            problems.append("%s: no item or derive produces it (%s)" % (bid, quantity))
    # the commands of the stage pages
    runs, jobs_run, pairs = stage_commands(pages)
    for s in sorted(runs):
        if not producers_of_sweep(m, s):
            problems.append("a stage page runs the sweep %s: no item runs it" % s)
    for j in sorted(jobs_run):
        if j in configs and j not in used:
            problems.append("a stage page runs the profile job %s: no item" % j)
    for reader, s in sorted(pairs):
        if not any(s in d["sweeps"] for d in derive_by_reader.get(reader, [])):
            problems.append("a stage page reads %s with %s: no [[derive]] entry has that pair" % (reader, s))
    # what the report lists as not run
    by_item = m.sweeps_run()
    for s in not_run_sweeps(report):
        s = s.strip("`")
        if s in sweeps:
            ids = by_item.get(s, [])
            if not ids or not all(m.item(i).get("needs") or m.item(i).get("skip") for i in ids):
                problems.append("the report lists %s as not run: its item must need the owner's environment or be skipped for a finding" % s)
    # every stage has items
    for st in sm.STAGES:
        if not any(st in i.get("stages", []) for i in m.items):
            problems.append("stage %s has no item" % st)
    return problems


# ------------------------------------------------------------------------------------------------------------------- the page

def esc(s):
    return str(s).replace("|", "\\|")


def md_table(header, rows):
    out = ["| " + " | ".join(header) + " |", "| " + " | ".join("---" for _ in header) + " |"]
    for r in rows:
        out.append("| " + " | ".join(esc(c) for c in r) + " |")
    return out


def first_command(i):
    lines = sm.command_lines(i)
    if i["kind"] == "env":
        return "read-only captures: " + ", ".join(c["name"] for c in i["capture"])
    c = lines[0].replace(sm.PLACEHOLDER_DATA, "<DATA>")
    return "`%s`" % c + (" (+%d more)" % (len(lines) - 1) if len(lines) > 1 else "")


def table_of(m, i):
    if i["kind"] == "sweep":
        names = sorted({r["sweep"] for r in i["runs"] if r.get("dir", "runs") == "runs"})
        return ", ".join("results/%s.md" % n for n in names) or "-"
    if i["kind"] == "profile":
        return "results/profiles/%s/" % i.get("name", i["job"])
    if i["kind"] in ("env", "validate", "build"):
        return "results/env.md"
    return "-"


def inventory_text(m):
    lines = ["# Suite inventory (P4-S10)", "",
             "Generated by `tools/bench/suite_inventory.py` from [tools/bench/suite.toml](../../../tools/bench/suite.toml) (the manifest), the sweep files, "
             "`tools/profile/configs.toml`, `results/` and the [report of the manual baseline](report.md); `tools/bench/suite_inventory.py --check` (a generator of the gate) "
             "fails when this page is stale or when one of the checks below fails. Do not edit.", "",
             "Everything the baseline stages S1 to S9 measured or derived, one row per item of the suite, in the order the suite runs them "
             "([design](suite-design.md)). Every number of the baseline is orientation only (profile `performance` for S1 to S4, `balanced` for S5 to S9, governor `powersave`): "
             "the suite labels its own runs by what it reads (`preflight`).", ""]
    by_group = {}
    for i in m.items:
        by_group[i["group"]] = by_group.get(i["group"], 0) + 1
    sweep_runs = sum(sm.run_count(m, i) for i in m.items if i["kind"] in ("sweep", "drift") and not i.get("skip") and not i.get("needs"))
    lines += ["## Summary", "",
              "%d items (%s); %d sweep runs of the items that run on this host without the owner's environment, counted from the sweep files (`python3 tools/bench/plan.py --all --summary`); "
              "%d sweep files, %d of them `ready`; %d profile configurations; %d derived readers and makers; %d entries out of the suite." % (
                  len(m.items), ", ".join("%s %d" % (g, by_group[g]) for g in sm.GROUPS if g in by_group), sweep_runs, len(sweep_names()),
                  sum(1 for s in sweep_names() if sm.sweep_of(s).status == "ready"), len(sm.profile_configs()), len(m.derives), len(m.outs)), ""]
    lines += ["## Items (collection phase, in run order)", "",
              "`needs`: a root step of the owner (see below) or a capability; an item that needs one is attempted only when `preflight` reads it, otherwise it is recorded "
              "`not run (environment not confirmed)` with this command. `skip`: a finding that makes the item fail by itself; recorded `not run (finding)`. `switch`: the item is off unless its flag is given (`validate`: `--with-validate`) and is recorded `not run (off by default: --with-validate)`; an item named with `--item` runs. "
              "`<DATA>` is the data directory of a run.", ""]
    rows = []
    for n, i in enumerate(m.items, 1):
        rows.append((n, "`%s`" % i["id"], i["group"], ", ".join(i.get("stages", [])) or "-", first_command(i), ", ".join(i.get("needs", [])) or ("skip " + i["skip"] if i.get("skip") else "switch " + i["switch"] if i.get("switch") else "nothing"),
                     sm.count_text(m, i), sm.leaves(i), table_of(m, i), ", ".join(i.get("sections", []))))
    lines += md_table(("no", "item", "group", "stage", "command", "needs", "count", "leaves (under <DATA>)", "table", "report sections"), rows)
    lines += ["", "## Root steps (the owner's; the suite prints them and never runs them)", ""]
    lines += md_table(("id", "commands", "ledger", "enables", "items that need it"),
                      [("`%s`" % s["id"], "; ".join("`%s`" % c for c in s["commands"]), ", ".join(s["ledger"]), s["enables"],
                        ", ".join("`%s`" % i["id"] for i in m.items if s["id"] in i.get("needs", [])) or "-") for s in m.root_steps])
    lines += ["", "## Out of the suite", ""]
    lines += md_table(("id", "stage", "why", "command by hand"), [("`%s`" % o["id"], ", ".join(o.get("stages", [])) or "-", o["reason"], "`%s`" % o["command"] if o["command"] not in ("none", "not tested") else o["command"]) for o in m.outs])
    lines += ["", "## Derived tables and readers (report phase)", "",
              "`{D}` is `<DATA>/runs`, `{P}` `<DATA>/profiles`, `{N}` `<DATA>/noise`, `{R}` `<DATA>/report`. A reader that is not written yet is marked *new*.", ""]
    lines += md_table(("id", "stage", "reader and arguments", "sweeps", "report sections"),
                      [("`%s`" % d["id"], ", ".join(d.get("stages", [])) or "-", "`%s %s`%s" % (d["reader"], " ".join(d["args"]), " (*new*)" if d.get("new") else ""),
                        ", ".join(d["sweeps"]) or "-", ", ".join(d.get("sections", []))) for d in m.derives])
    lines += ["", "## Profile jobs", "", "One row per job of `tools/profile/configs.toml`; `takes` above 1 are short takes beside the full one.", ""]
    configs = sm.profile_configs()
    pair_of = {}
    for p in m.pairs:
        pair_of.setdefault(p["probe"], []).append("%s of %s (%s)" % (p["bottleneck"], p["base"], p["metric"]))
    rows = []
    for i in m.items:
        if i["kind"] != "profile":
            continue
        c = configs[i["job"]]
        rows.append(("`%s`" % i.get("name", i["job"]), "%s %s=%s" % (c["sweep"], sm.sweep_of(c["sweep"]).vary_param, c["value"]), i["takes"],
                     "; ".join(pair_of.get(i.get("name", i["job"]), [])) or "-", ", ".join(c.get("findings", []))))
    lines += md_table(("job (folder)", "sweep point", "takes", "probe of", "findings"), rows)
    r = m.rule
    lines += ["", "Rule that adds jobs from the collected data: %s" % r.get("text", ""), ""]
    lines += ["## results/ and what produces it", ""]
    sweeps = set(sweep_names())
    stem_rows = {}
    for rel in results_files():
        sp = split_file(rel, sweeps)
        if sp and sp[1] == "table":
            stem_rows.setdefault(sp[0], []).append(os.path.basename(rel))
    lines += ["Tables of sweeps (`results/<sweep>.md`, `.csv`, `.runs.csv`, `.compare.csv`; plots in `results/plots/`): the sweep, the items that run it.", ""]
    lines += md_table(("sweep", "status", "items", "stage"),
                      [("`%s`" % s, sm.sweep_of(s).status, ", ".join("`%s`" % x for x in producers_of_sweep(m, s)),
                        ", ".join(sorted({st for x in producers_of_sweep(m, s) for st in m.item(x).get("stages", [])}))) for s in sorted(stem_rows)])
    lines += ["", "Other files:", ""]
    lines += md_table(("file", "produced by", "note"), [("results/%s" % a["file"], ", ".join("`%s`" % p for p in a["producer"]), a.get("note", "")) for a in m.artifacts])
    folders = profile_folders()
    lines += ["", "Profile folders of `results/profiles/` (%d): the take of each item is `<name>`, `.r2`, `.r3`; the scratch-build probe is out of the suite." % len(folders), ""]
    lines += ["", "## The numbers of the manual baseline and what produces them", "",
              "From the table of numbers to compare of the [baseline report](report.md); the sweeps and jobs of each command are items, its readers are derive entries.", ""]
    rows = []
    derive_by_reader = {}
    for d in m.derives:
        derive_by_reader.setdefault(os.path.basename(d["reader"])[:-3], []).append(d)
    jobs = set(configs)
    for bid, quantity, cmd in baseline_rows():
        its, drs = [], []
        for tok in TICK.findall(cmd):
            for w in re.findall(r"[A-Za-z0-9_]+(?:\.py)?", tok):
                if w in sweeps:
                    its += producers_of_sweep(m, w)
                elif w in jobs:
                    its.append("profile-" + w)
                elif w.endswith(".py") and w[:-3] in derive_by_reader:
                    drs += [d["id"] for d in derive_by_reader[w[:-3]] if set(d["sweeps"]) & {x for x in re.findall(r"[A-Za-z0-9_]+", cmd) if x in sweeps} or not d["sweeps"]]
        for b in m.bls:
            if b["id"] == bid:
                its += [x for x in b["produced_by"] if x in m.item_ids()]
                drs += [x for x in b["produced_by"] if x not in m.item_ids()]
        rows.append((bid, quantity, ", ".join("`%s`" % x for x in sorted(set(its))) or "-", ", ".join("`%s`" % x for x in sorted(set(drs))) or "-"))
    lines += md_table(("id", "quantity", "items", "readers"), rows)
    lines += ["", "## Stages", ""]
    rows = []
    for st in sm.STAGES:
        rows.append((st, ", ".join("`%s`" % i["id"] for i in m.items if st in i.get("stages", [])) or "-"))
    lines += md_table(("stage", "items"), rows)
    lines += ["", "## Report sections", ""]
    rows = []
    for s in m.sections:
        rows.append(("`%s`" % s["id"], s["title"], ", ".join(s.get("pages", [])) or "-",
                     "%d items, %d derived" % (sum(1 for i in m.items if s["id"] in i.get("sections", [])), sum(1 for d in m.derives if s["id"] in d.get("sections", [])))))
    lines += md_table(("id", "title", "stage pages", "read by"), rows)
    return "\n".join(lines) + "\n"


# ------------------------------------------------------------------------------------------- the generated blocks of the design page

# The items of the design page's parallel example: one of each kind of waiting (a validation check, the drift guard, sweeps that overlap, a sweep that needs every core, a noise take after
# its reference take, a sweep that needs more cores than a lane, a skipped row, a row of the namespaces, the probe, profile jobs of two sizes).
JOBS_EXAMPLE_ITEMS = ["build", "validate-loss", "drift-start", "msgsize_iops", "msgsize_bulk", "cores_iops", "noise-take-b", "reqresp_fairness_overload", "loss_wide", "loss_wide_shim",
                      "loss_wide_shim-raw-udp", "reqresp_rtt", "eviction-probe", "profile-reqresp_open1", "profile-reqresp_cores1", "profile-reqresp_cores4", "drift-end"]


def blocks(m):
    st = sm.EXAMPLE_STATE
    plan = sm.format_plan(m, st, groups=["mdp-loss"])
    suite = sm.example_suite(m)
    files = {"reqresp_burst_loss": [("runs/reqresp_burst_loss/", False)]}
    check, _ = sm.format_check(m, suite, sm.label_of(st), sm.EXAMPLE_NAME, files, groups=["mdp-loss"])
    smoke = sm.format_plan(m, st, groups=["env", "baseline"], profile="smoke")
    quick = sm.format_plan(m, st, groups=["env"], scale="quick")
    pool, reserved = suite_schedule.example_cores()
    jobs = sm.format_plan(m, st, ids=JOBS_EXAMPLE_ITEMS, scale="quick", jobs=4, pool=pool, reserved=reserved)
    pre = sm.format_preflight(m, st)
    val_off = sm.format_plan(m, st, groups=["env"])
    val_on = sm.format_plan(m, st, groups=["env"], switches=("validate",))
    val_jobs = sm.format_plan(m, st, groups=["env"], scale="quick", jobs=4, pool=pool, reserved=reserved)
    return {"plan-example": plan, "plan-smoke-example": smoke, "plan-quick-example": quick, "plan-jobs-example": jobs, "plan-validate-example": val_off,
            "plan-validate-on-example": val_on, "plan-validate-jobs-example": val_jobs, "check-example": check, "preflight-example": pre}


def apply_blocks(text, blks):
    for name, body in blks.items():
        begin = "<!-- generated:begin %s -->" % name
        end = "<!-- generated:end %s -->" % name
        a, b = text.find(begin), text.find(end)
        if a < 0 or b < 0:
            raise SystemExit("suite_inventory: %s has no block %s" % (DESIGN, name))
        text = text[: a + len(begin)] + "\n```\n" + body.rstrip("\n") + "\n```\n" + text[b:]
    return text


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--check", action="store_true")
    a = ap.parse_args(argv)
    m = sm.load()
    problems = check_all(m)
    want = {INVENTORY: inventory_text(m)}
    if os.path.exists(DESIGN):
        want[DESIGN] = apply_blocks(read(DESIGN), blocks(m))
    if a.check:
        for path, text in want.items():
            if not os.path.exists(path) or read(path) != text:
                problems.append("%s is not what the inputs give (run tools/bench/suite_inventory.py)" % os.path.relpath(path, ROOT))
    else:
        for path, text in want.items():
            with open(path, "w", encoding="utf8") as fh:
                fh.write(text)
            print("wrote " + os.path.relpath(path, ROOT))
    for p in problems:
        print("suite_inventory: " + p, file=sys.stderr)
    if problems:
        return 1
    if a.check:
        print("suite_inventory: ok (%d items)" % len(m.items))
    return 0


if __name__ == "__main__":
    sys.exit(main())
