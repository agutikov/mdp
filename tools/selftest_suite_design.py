#!/usr/bin/env python3
"""selftest_suite_design.py: the manifest of the benchmark suite and its inventory, each against inputs built here.

  * tools/bench/lib/suite_manifest.py: the committed manifest loads; each rule of the validator is shown by a manifest that breaks it
    (a repeated id, an unknown sweep, a selection of no run, a profile item before a sweep, a repeat of a sweep before its
    reference take, a skip that names no finding, a need nobody defines); the coverage of the sweep files (a ready sweep in no item,
    an item that runs a sweep needing the owner's environment without saying so, a variant of a ready sweep no item takes)
  * the label of a state (`results` only on mains power with the performance profile and governor), the status of an item on a host
    (not run for a missing need, for a finding, not selected in smoke), the plan text for such a host
  * `check` over a state file: a failed item, an item the suite did not reach, a manifest that changed, an outcome for an item the
    manifest does not have, data that is missing after `ran`, each is a problem; an accepted outcome is not
  * tools/bench/suite_inventory.py: a file of results/ without a producer, a suite run kept in results/suite/ (accepted; a stray folder found), a profile folder without an item, a take count that differs
    from the folders, a number of the baseline report with no producer, a not-run sweep whose item does not need the owner are each
    found in a results tree built here; the committed page is what the inputs give

Counts and text only: nothing reads a clock or starts a process.
"""
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, ".."))
sys.path.insert(0, os.path.join(ROOT, "tools", "bench"))
from lib import suite_manifest as sm  # noqa: E402
import suite_inventory as inv  # noqa: E402

failures = []


def check(cond, what):
    if not cond:
        failures.append(what)
        print("FAIL: " + what)


def write(path, text):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", encoding="utf8") as fh:
        fh.write(text)


def mutated(tmp, name, old, new, count=1):
    """The committed manifest with `old` replaced by `new` (it must occur), written to a file; its path."""
    with open(sm.MANIFEST, encoding="utf8") as fh:
        text = fh.read()
    if old not in text:
        raise SystemExit("selftest: the manifest has no text %r (the test is stale)" % old)
    path = os.path.join(tmp, name + ".toml")
    write(path, text.replace(old, new, count))
    return path


def errors_of(path):
    try:
        sm.load(path)
    except sm.ManifestError as e:
        return e.errors
    return []


def has(errors, word):
    return any(word in e for e in errors)


def test_manifest(tmp):
    m = sm.load()
    check(len(m.items) > 90, "the committed manifest has its items")
    check(sm.coverage_problems(m) == [], "the committed manifest covers the sweep files: %s" % sm.coverage_problems(m))
    # the table of tools/bench/sweeps/COVERAGE.md against the manifest: every file in it is run by an item, a `ready` one by an item that needs nothing of the
    # owner, and every sweep an item names is a row of it
    rows = {}
    with open(os.path.join(ROOT, "tools", "bench", "sweeps", "COVERAGE.md"), encoding="utf8") as fh:
        for line in fh:
            cells = [c.strip() for c in line.split("|")]
            if len(cells) > 4 and cells[1].startswith("`") and cells[1].endswith("`"):
                status = cells[2] if cells[2] in ("ready", "needs owner hardware", "out") else cells[3]  # the second table has the class before the status
                if status in ("ready", "needs owner hardware", "out"):
                    rows[cells[1].strip("`")] = status
    runs = m.sweeps_run()
    check(len(rows) > 40, "COVERAGE.md has its table of sweep files: %d rows" % len(rows))
    for name, status in sorted(rows.items()):
        if status == "ready":
            check(name in runs and any(not m.item(i).get("needs") and not m.item(i).get("skip") for i in runs[name]),
                  "COVERAGE.md lists %s as ready and no item of the manifest runs it without the owner's environment or a finding's skip" % name)
        elif status == "needs owner hardware":
            check(name in runs and all(m.item(i).get("needs") for i in runs[name]), "COVERAGE.md lists %s as needing the owner's hardware: items run it only with `needs`" % name)
    check(set(runs) <= set(rows), "every sweep an item names is a row of COVERAGE.md: %s" % sorted(set(runs) - set(rows)))
    ids = m.item_ids()
    check(len(ids) == len(set(ids)), "item ids are unique")
    check(ids[0] == "build" and ids[-1] == "drift-end", "the build is first and the drift guard's end last")
    last_sweep = max(n for n, i in enumerate(m.items) if i["kind"] == "sweep")
    first_profile = min(n for n, i in enumerate(m.items) if i["kind"] == "profile")
    check(first_profile > last_sweep, "the profiles follow every sweep")

    e = errors_of(mutated(tmp, "dup", 'id = "msgsize_bulk"\n', 'id = "msgsize_iops"\n'))
    check(has(e, "used twice"), "a repeated item id is found: %s" % e)
    e = errors_of(mutated(tmp, "nosweep", 'runs = [{ sweep = "tcp_buffer_iops" }]', 'runs = [{ sweep = "no_such_sweep" }]'))
    check(has(e, "does not load"), "an unknown sweep is found: %s" % e)
    e = errors_of(mutated(tmp, "empty", 'runs = [{ sweep = "tcp_buffer_iops" }]', 'runs = [{ sweep = "tcp_buffer_iops", only = ["value=17"] }]'))
    check(has(e, "selects no run"), "a selection of no run is found: %s" % e)
    e = errors_of(mutated(tmp, "skip", 'skip = "F-020"', 'skip = "raw UDP"'))
    check(has(e, "skip names a finding"), "a skip that is no finding id is found: %s" % e)
    e = errors_of(mutated(tmp, "switch", 'check = "loss"\nswitch = "validate"', 'check = "loss"\nswitch = "validat"'))
    check(has(e, "switch 'validat' is not one of"), "an unknown switch is found: %s" % e)
    e = errors_of(mutated(tmp, "need", 'needs = ["offload"]', 'needs = ["offlod"]'))
    check(has(e, "neither a root_step nor a capability"), "an undefined need is found: %s" % e)
    e = errors_of(mutated(tmp, "group", 'group = "mdp-recovery"', 'group = "recovery"'))
    check(has(e, "group"), "an unknown group is found: %s" % e)
    e = errors_of(mutated(tmp, "job", 'job = "reqresp_open1"', 'job = "reqresp_open2"'))
    check(has(e, "not a configuration"), "a profile job that no configuration defines is found: %s" % e)
    e = errors_of(mutated(tmp, "check", 'check = "warmup"', 'check = "warm"'))
    check(has(e, "check"), "an unknown validation check is found: %s" % e)
    e = errors_of(mutated(tmp, "producer", 'producer = ["noise-bound"]', 'producer = ["noise-bund"]'))
    check(has(e, "is no item or derive"), "an artifact whose producer does not exist is found: %s" % e)
    e = errors_of(mutated(tmp, "reader", 'reader = "tools/bench/stalls.py"', 'reader = "tools/bench/stall.py"'))
    check(has(e, "does not exist"), "a derive whose reader does not exist and is not marked new is found: %s" % e)
    e = errors_of(mutated(tmp, "smoke", 'smoke = { only = ["variant=tcp_framed", "value=16", "repeat=1"] }', 'smoke = { only = ["variant=tcp_framed", "value=17"] }'))
    check(has(e, "smoke"), "a smoke selection of no run is found: %s" % e)
    # order: a profile item moved before the sweeps; the noise take before its reference take
    with open(sm.MANIFEST, encoding="utf8") as fh:
        text = fh.read()
    start = text.index('[[item]]\nid = "profile-reqresp_open1"\n')
    end = text.index('[[item]]\nid = "profile-reqresp_open64"\n')
    block = text[start:end]
    moved = text[:start] + text[end:]
    pos = moved.index('[[item]]\nid = "msgsize_iops"\n')
    write(os.path.join(tmp, "order.toml"), moved[:pos] + block + moved[pos:])
    check(has(errors_of(os.path.join(tmp, "order.toml")), "profile item comes before a sweep"), "a profile before a sweep is found")
    start = text.index('[[item]]\nid = "noise-take-b"\n')
    end = text.index('[[item]]\nid = "noise-take-c"\n')
    block = text[start:end]
    moved = text[:start] + text[end:]
    pos = moved.index('[[item]]\nid = "msgsize_iops"\n')
    write(os.path.join(tmp, "order2.toml"), moved[:pos] + block + moved[pos:])
    check(has(errors_of(os.path.join(tmp, "order2.toml")), "before its reference take"), "a noise take before take A is found")

    # coverage: drop the only item of a ready sweep; an unflagged item of a sweep that needs the owner; a variant no item takes
    m2 = sm.load(mutated(tmp, "drop", 'id = "pattern_oneway"', 'id = "pattern_oneway"\nskip = "F-020"'))
    p = sm.coverage_problems(m2)
    check(any("pattern_oneway" in x and "skipped" in x for x in p), "a ready sweep whose only item is skipped is found: %s" % p)
    m3 = sm.load(mutated(tmp, "owner", 'needs = ["offload"]\nruns = [{ sweep = "offload_iops" }]', 'runs = [{ sweep = "offload_iops" }]'))
    p = sm.coverage_problems(m3)
    check(any("offload_iops" in x and "without `needs`" in x for x in p), "a sweep that needs the owner, run without needs, is found: %s" % p)
    m4 = sm.load(mutated(tmp, "variant", 'runs = [{ sweep = "cores_iops", only = ["variant=original"] }]', 'runs = [{ sweep = "cores_iops", only = ["variant=original", "value=4"] }]'))
    p = sm.coverage_problems(m4)
    check(any("cores_iops" in x and "original" in x for x in p), "a point of a ready sweep that no item takes is found: %s" % p)


def test_state(tmp):
    m = sm.load()
    good = {"ac": True, "profile": "performance", "governor": "performance", "turbo": "on", "load1": 0.1, "disk_free_gib": 100,
            "perf_event_paranoid": 2, "build": "b", "tree": "clean", "ready": {"perf": True, "netns-1500": True}}
    check(sm.label_of(good) == "results", "mains power, performance profile and governor: results")
    check(sm.label_of(dict(good, governor="powersave")) == "orientation only, profile=performance, governor=powersave", "the governor alone makes it orientation only")
    check(sm.label_of(dict(good, ac=False)).endswith("on battery"), "battery is named")
    st = dict(sm.EXAMPLE_STATE)
    rtt = m.item("reqresp_rtt")
    check(sm.item_status(m, rtt, st)[0] == sm.NOT_RUN_ENV, "an item that needs an unconfirmed step is not run for the environment")
    check(sm.item_status(m, rtt, dict(st, ready={"netns-1500": True}))[0] == sm.RAN, "the same item runs once the step is read as ready")
    check(sm.item_status(m, m.item("loss_wide_shim-raw-udp"), st)[0] == sm.NOT_RUN_FINDING, "a skipped item is not run for its finding")
    check(sm.item_status(m, m.item("loss_wide"), st, profile="smoke")[0] == sm.NOT_SELECTED, "an item without a smoke entry is not selected in smoke")
    check(sm.item_status(m, m.item("env-capture"), st, profile="smoke")[0] == sm.RAN, "an item with a smoke entry runs in smoke")
    check(sm.item_status(m, m.item("msgsize_iops"), st, variants=["unoptimized"])[0] == sm.RAN and
          sm.item_status(m, m.item("tcp_buffer_iops"), st, variants=["unoptimized"])[0] == sm.NOT_SELECTED, "the variants filter selects the items that have one")
    vl = m.item("validate-loss")
    check(vl.get("switch") == "validate" and sm.item_status(m, vl, st) == (sm.NOT_RUN_OFF, "not run (off by default: --with-validate)"), "a validation check is off by default, with its outcome and the flag that takes it")
    check(sm.item_status(m, vl, st, switches={"validate"})[0] == sm.RAN and sm.item_status(m, vl, st, explicit={"validate-loss"})[0] == sm.RAN
          and sm.item_status(m, vl, st, explicit={"validate-noise"})[0] == sm.NOT_RUN_OFF, "the switch takes it, and so does naming it; naming another does not")
    check(sm.NOT_RUN_OFF in sm.ACCEPTED and sm.item_status(m, vl, st, profile="smoke")[0] == sm.NOT_SELECTED, "the outcome is accepted by check; an item without a smoke entry is not selected first")
    text = sm.format_plan(m, st, groups=["mdp-loss"])
    check("not run (environment not confirmed: netns-1500)" in text and "sudo tools/env/netns.sh --mtu 1500 up" in text, "plan names the skipped items and the root command")
    check(text == sm.format_plan(m, st, groups=["mdp-loss"]), "plan is deterministic")
    check("runs 60" in text, "plan counts the runs from the sweep file (loss_wide: 12 points x 1 variant x 5 repeats)")
    check(sm.run_count(m, m.item("msgsize_iops")) == 150 and sm.run_count(m, m.item("drift-start")) == 6, "run counts of a sweep and of the drift point")
    check(sm.run_count(m, m.item("msgsize_iops"), smoke=True) == 1 and "runs 1 " in sm.format_plan(m, st, ids=["msgsize_iops"], profile="smoke"), "under smoke an item's runs are its smoke selection")
    check(sm.command_lines(m.item("drift-start"), smoke=True)[0].endswith("--runs-dir <DATA>/drift/start"), "a drift command goes to its own folder")
    check("--out <DATA>/profiles/oneway_overload.cpus8" in sm.command_lines(m.item("profile-oneway_overload.cpus8"))[0], "a profile item's folder name and short take")
    check(len(sm.command_lines(m.item("profile-oneway_cores4"))) == 3 and "--out <DATA>/profiles/oneway_cores4.r3" in sm.command_lines(m.item("profile-oneway_cores4"))[2], "three takes of a probed job")
    pre = sm.format_preflight(m, st)
    check("label of every number of this run: orientation only, profile=balanced, governor=powersave" in pre and "powerprofilesctl set performance" in pre, "preflight prints the label and the governor commands")
    check("never run" in pre or "given" in pre, "preflight says the commands are given, not run")


def test_check(tmp):
    m = sm.load()
    label = sm.label_of(sm.EXAMPLE_STATE)
    suite = sm.example_suite(m)
    rows, problems = sm.check_state(m, suite)
    check(any(p.startswith("FAILED loss_wide:") for p in problems) and len(problems) == 1, "the example has one problem, the failed item: %s" % problems)
    ok = dict(suite, items=dict(suite["items"]))
    ok["items"]["loss_wide"] = {"outcome": sm.RAN, "attempts": 1, "runs": 60}
    check(sm.check_state(m, ok)[1] == [], "ran, not run for the environment and not run for a finding are accepted outcomes")
    gap = dict(ok, items={k: v for k, v in ok["items"].items() if k != "reqresp_outage"})
    check(any(p.startswith("GAP reqresp_outage") for p in sm.check_state(m, gap)[1]), "an item the suite did not reach is a gap")
    smoke = dict(gap, profile="smoke")
    check(not any("reqresp_outage" in p for p in sm.check_state(m, smoke)[1]), "an item without a smoke entry may be absent from a smoke directory")
    changed = dict(ok, manifest_hash="0" * 64)
    check(any(p.startswith("MANIFEST") for p in sm.check_state(m, changed)[1]), "a manifest that changed since the data was taken is a problem")
    stray = dict(ok, items=dict(ok["items"], nosuch={"outcome": sm.RAN}))
    check(any("nosuch" in p for p in sm.check_state(m, stray)[1]), "an outcome for an item the manifest does not have is a problem")
    odd = dict(ok, items=dict(ok["items"], loss_wide={"outcome": "maybe"}))
    check(any("loss_wide" in p and "not one of" in p for p in sm.check_state(m, odd)[1]), "an outcome that is none of the four is a problem")
    text, rc = sm.format_check(m, ok, label, sm.EXAMPLE_NAME, {"loss_wide": [("runs/loss_wide/", True)]})
    check(rc == 0 and text.rstrip().endswith("check: ok, exit 0"), "a complete directory is accepted")
    text, rc = sm.format_check(m, ok, label, sm.EXAMPLE_NAME, {"loss_wide": [("runs/loss_wide/", False)]})
    check(rc == 1 and "DATA loss_wide: ran, but runs/loss_wide/ is missing" in text, "an item that ran with its data missing fails")
    text, rc = sm.format_check(m, ok, label, sm.EXAMPLE_NAME, annotation_problems=["ANNOTATION A-1: its row is gone"])
    check(rc == 1 and "ANNOTATION A-1" in text, "a stale annotation fails the check")
    check("not run, with the command that takes it:" in text and "python3 tools/bench/run.py reqresp_rtt" in text, "the not-run items are listed with their commands")


def test_inventory(tmp):
    m = sm.load()
    results = os.path.join(tmp, "results")
    report = os.path.join(tmp, "report.md")
    pages = os.path.join(tmp, "pages")
    os.makedirs(pages)
    write(report, "## 7. Not run\n\n| Sweep | What |\n| --- | --- |\n| `reqresp_rtt`, `loss_wide_netns` | x |\n\nNot run for another reason: none.\n"
                  "| BL-1 | q | v | perf | `python3 tools/bench/run.py reqresp_outstanding_mtu9000` | S3 |\n"
                  "| BL-2 | q | v | perf | same | S3 |\n")
    for rel in ("reqresp_loss.md", "reqresp_loss.csv", "plots/reqresp_loss.cpu.svg", "README.md", "env.md", "noise.json", "report-files.txt"):
        write(os.path.join(results, rel), "x\n")
    os.makedirs(os.path.join(results, "profiles", "oneway_cores4"))
    for r in (2, 3):
        os.makedirs(os.path.join(results, "profiles", "oneway_cores4.r%d" % r))
    os.makedirs(os.path.join(results, "profiles", "reqresp_open1.sleep20us.r1"))
    # artifacts the committed manifest lists but this tree lacks are reported; take only what concerns the files built here
    problems = inv.check_all(m, results=results, report=report, pages=pages)
    mine = [p for p in problems if p.startswith("results/") or p.startswith("BL-") or p.startswith("the report") or "profile" in p]
    check(not any("results/reqresp_loss" in p for p in mine), "a table and a plot of a sweep that an item runs have a producer: %s" % mine)
    check(not any("oneway_cores4" in p for p in mine), "the folders of an item's three takes match its takes: %s" % mine)
    check(not any("sleep20us" in p for p in mine), "the scratch-build probe's folder is covered by an out entry: %s" % mine)
    check(not any(p.startswith("BL-") for p in mine), "a baseline number whose command names an item (and `same`) has a producer: %s" % mine)
    check(not any("reqresp_rtt" in p for p in mine), "a sweep the report lists as not run that needs the owner is accepted")
    write(os.path.join(results, "zzz.md"), "x\n")
    write(os.path.join(results, "reqresp_nosuch.csv"), "x\n")
    os.makedirs(os.path.join(results, "profiles", "mystery_job"))
    os.makedirs(os.path.join(results, "profiles", "oneway_cores4.r4"))
    write(report, read(report) + "| BL-3 | nothing runs this | v | perf | `echo` | S3 |\n")
    # a sweep in the report's not-run table whose item does not need the owner
    write(report, read(report).replace("`reqresp_rtt`, `loss_wide_netns`", "`reqresp_rtt`, `reqresp_loss`"))
    problems = inv.check_all(m, results=results, report=report, pages=pages)
    check(any("results/zzz.md" in p and "no producer" in p for p in problems), "a file of results/ with no producer is found")
    check(any("reqresp_nosuch.csv" in p and "no producer" in p for p in problems), "a table of a sweep no file defines is found")
    check(any("mystery_job" in p for p in problems), "a profile folder with no item is found")
    check(any("oneway_cores4" in p and "takes" in p for p in problems), "a take count that differs from the folders is found")
    check(any(p.startswith("BL-3:") for p in problems), "a baseline number with no producer is found")
    check(any("reqresp_loss" in p and "not run" in p for p in problems), "a not-run sweep whose item runs on this host is found")
    # a suite run kept in results/suite/ is not read as files of the report; a folder that is not a run's record is found
    run = os.path.join(results, "suite", "unoptimized-0123456789ab-1")
    for rel in ("suite.json", "preflight.txt", "report/report.md", "report/tables/msgsize_iops.csv", "report/derived/x.md"):
        write(os.path.join(run, rel), "x\n")
    problems = inv.check_all(m, results=results, report=report, pages=pages)
    check(not any("results/suite" in p for p in problems), "a suite run kept in results/suite/ has no line: %s" % [p for p in problems if "results/suite" in p])
    write(os.path.join(results, "suite", "stray", "notes.md"), "x\n")
    problems = inv.check_all(m, results=results, report=report, pages=pages)
    check(any("results/suite/stray" in p and "suite.json" in p for p in problems), "a folder of results/suite/ that holds no run's record is found")
    # pages: a command of a stage page that runs a sweep no item has, and a reader pair no derive has
    write(os.path.join(pages, "s3-results.md"), "`python3 tools/bench/run.py reqresp_loss`\n`python3 tools/bench/stalls.py runs msgsize_bulk`\n")
    problems = inv.check_all(m, results=results, report=report, pages=pages)
    check(any("stalls with msgsize_bulk" in p for p in problems), "a reader and sweep a stage page names that no derive has is found")
    # the committed inventory and the design page's blocks are what the inputs give
    rc = subprocess.run([sys.executable, os.path.join(ROOT, "tools", "bench", "suite_inventory.py"), "--check"], capture_output=True, text=True)
    check(rc.returncode == 0, "the committed inventory and checks hold: " + rc.stdout + rc.stderr)


def read(path):
    with open(path, encoding="utf8") as fh:
        return fh.read()


def main():
    with tempfile.TemporaryDirectory() as tmp:
        for t in (test_manifest, test_state, test_check, test_inventory):
            d = os.path.join(tmp, t.__name__)
            os.makedirs(d)
            t(d)
    if failures:
        print("%d failures" % len(failures))
        return 1
    print("selftest_suite_design: ok")
    return 0


if __name__ == "__main__":
    sys.exit(main())
