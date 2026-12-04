"""The processing phase of the suite: `report DATA` makes `<DATA>/report/` from the data directory only, byte for byte the same every time.

What it runs, in this order (every step is a command that is written into its output; nothing here reads a clock or the host):

  1. `check` of the data directory (suite_manifest.format_check, with the annotations): its verdict is the head of the report;
  2. the noise bound, re-derived from take A (the suite's own runs of the four reference sweeps) and the takes B and C (`[[derive]] noise-bound`: tools/bench/noise.py);
  3. the tables and plots of every sweep (`[[derive]] report-tables`: tools/bench/report.py, `--orientation` exactly when the label says so, the bound of step 2);
  4. the other `[[derive]]` entries in manifest order, each over the sweeps of its list that ran (the readers named in the manifest, run as commands; the suite's own are
     tools/bench/lib/suite_report.py: ranking, drift, flags, hypotheses, crossovers), the output of each in `derived/<id>.md` with its command;
  5. the annotations (suite_report_notes.py), evaluated against the numbers;
  6. a page per section id of the manifest (`sections/<id>.md`), `report.md` (the sections in order, the check verdict first), `ranking.md`, `annotations.md`,
     `sources.json` (every generated number of the section pages with the row of `tables/` it was read from) and `report-files.txt`.

The report is made in a scratch folder and then put in place (`report`) or compared with what is there (`report --check`: every file byte for byte, the tables by
`tools/bench/report.py --check`, so that a picture is held to its source even where matplotlib is absent). Runs flagged after the retake and `aside/` are not in any number:
the tables count a run with a flag as left out and the anomaly flags name them.
"""
import csv
import glob
import io
import json
import os
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
BENCH = os.path.abspath(os.path.join(HERE, ".."))
ROOT = os.path.abspath(os.path.join(BENCH, "..", ".."))
sys.path.insert(0, BENCH)
from lib import noisebound as nz, suite_data, suite_manifest as sm, suite_report_notes as notes  # noqa: E402

PY = sys.executable
HANDLED = ("noise-bound", "report-tables")
OWN_READER = "tools/bench/lib/suite_report.py"
FILES = "report-files.txt"
SOURCES = "sources.json"


class ReportError(Exception):
    pass


# --------------------------------------------------------------------------------------------------------------------------- commands

def subst(arg, data, rep):
    return (arg.replace("{DATA}", data).replace("{D}", os.path.join(data, "runs")).replace("{P}", os.path.join(data, "profiles"))
            .replace("{N}", os.path.join(data, "noise")).replace("{R}", rep))


def shown(text, data, rep, tmp_rep=None):
    """Paths of this run's scratch and data folders written as the placeholders the report uses."""
    for a, b in ((tmp_rep, "<DATA>/report"), (rep, "<DATA>/report"), (data, "<DATA>")):
        if a:
            text = text.replace(a, b)
    return text


def run(argv, data, rep):
    p = subprocess.run(argv, cwd=ROOT, capture_output=True, text=True, env=dict(os.environ, PYTHONDONTWRITEBYTECODE="1"))
    return p.returncode, shown(p.stdout, data, rep), shown(p.stderr, data, rep)


def command_text(reader, args):
    return ("python3 %s %s" % (reader, " ".join(args))).strip()


def present_sweeps(runs_dir):
    out = []
    if os.path.isdir(runs_dir):
        for n in sorted(os.listdir(runs_dir)):
            d = os.path.join(runs_dir, n)
            if n.startswith("_") or n == "profiles" or not os.path.isdir(d):
                continue
            if any(os.path.isfile(os.path.join(d, r, "status.json")) for r in os.listdir(d)):
                out.append(n)
    return out


def demote(text, by=1):
    out, fence = [], False
    for line in text.split("\n"):
        if line.startswith("```"):
            fence = not fence
        out.append(("#" * by + line) if (line.startswith("#") and not fence) else line)
    return "\n".join(out)


def num(x):
    return "-" if x in (None, "") else ("%.6g" % float(x))


# --------------------------------------------------------------------------------------------------------------------------- the build

class Build:
    def __init__(self, data, manifest, ann_dir=None, noise_file=None):
        self.data, self.m = os.path.abspath(data), manifest
        self.ann_dir = ann_dir or notes.ANNOTATIONS
        self.noise_override = noise_file
        d = suite_data.Data(self.data)
        self.doc = d.load()
        self.label = self.doc["label"]
        self.orientation = self.label != sm.LABEL_RESULTS
        self.runs_dir = os.path.join(self.data, "runs")
        self.present = present_sweeps(self.runs_dir)
        self.files = {}
        self.derived = {}      # id -> (ran?, text, command, problem or None)
        self.problems = []     # (class, text)
        self.noise_note = ""
        self.has_noise = False
        self.sources = []

    # ------------------------------------------------------------------------------------------------------------- scratch helpers
    def add(self, rel, text):
        self.files[rel] = text.encode() if isinstance(text, str) else text

    def derive_entry(self, ident):
        return next(d for d in self.m.derives if d["id"] == ident)

    # --------------------------------------------------------------------------------------------------------------------- the noise
    def make_noise(self, rep):
        d = self.derive_entry("noise-bound")
        cmd_args = ["<DATA>/runs"] + [a.replace("{N}", "<DATA>/noise").replace("{R}", "<DATA>/report").replace("{D}", "<DATA>/runs") for a in d["args"][1:]]
        out = os.path.join(rep, "noise.json")
        if self.noise_override:
            shutil.copy(self.noise_override, out)
            self.has_noise = True
            self.noise_note = "given: `%s` was supplied with `--noise`; it is not derived from this directory's takes" % os.path.basename(self.noise_override)
            self.derived["noise-bound"] = (True, "", "(given, not derived)", None)
            return
        if self.doc.get("scale") == "quick":
            self.noise_note = ("not derived: QUICK SCALE: the takes of this directory are runs of at most %d repeats of %g s, which say nothing of the noise of full runs; a bound taken "
                               "from a full directory can be given with `--noise FILE`" % (sm.runner.QUICK["repeats"], sm.runner.QUICK["duration_s"]))
            self.derived["noise-bound"] = (False, self.noise_note, "", None)
            return
        takes = [self.data + "/noise/take-b", self.data + "/noise/take-c"]
        missing = [t for t in takes if not os.path.isdir(t)]
        if missing or not os.path.isdir(self.runs_dir):
            self.noise_note = "not derived: %s" % ("no take directory (%s)" % ", ".join(os.path.relpath(t, self.data) for t in missing) if missing else "no runs")
            self.derived["noise-bound"] = (False, self.noise_note, "", None)
            return
        argv = [PY, os.path.join(ROOT, d["reader"])] + [subst(a, self.data, rep) for a in d["args"]] + ["--state", self.label, "--source", "python3 tools/bench/suite.py report <DATA>"]
        rc, so, se = run(argv, self.data, rep)
        cmd = command_text(d["reader"], cmd_args + ["--state", "'%s'" % self.label, "--source", "'python3 tools/bench/suite.py report <DATA>'"])
        if rc != 0 or not os.path.exists(out):
            self.noise_note = "not derived: %s" % ((se or so).strip().splitlines() or ["the reader failed"])[-1]
            self.derived["noise-bound"] = (False, self.noise_note, cmd, (se or so).strip())
            self.problems.append(("NOISE", self.noise_note))
            return
        self.has_noise = True
        self.noise_note = "derived from take A (this directory's runs of the four reference sweeps), take B and the confirming take C"
        self.derived["noise-bound"] = (True, "", cmd, None)

    # --------------------------------------------------------------------------------------------------------------------- the tables
    def make_tables(self, rep):
        d = self.derive_entry("report-tables")
        tables = os.path.join(rep, "tables")
        extra = (["--orientation"] if self.orientation else []) + (["--noise", os.path.join(rep, "noise.json")] if self.has_noise else [])
        if not self.present:
            self.derived["report-tables"] = (False, "no sweep ran in this directory", "", None)
            return
        argv = [PY, os.path.join(ROOT, d["reader"]), self.runs_dir, "--out", tables] + extra
        rc, so, se = run(argv, self.data, rep)
        cmd = command_text(d["reader"], ["<DATA>/runs", "--out", "<DATA>/report/tables"] + [a.replace(rep, "<DATA>/report") for a in extra])
        problem = None
        if rc != 0:
            problem = (se or so).strip()
            self.problems.append(("TABLES", "tools/bench/report.py exit %d: %s" % (rc, " | ".join(problem.splitlines()[:3]))))
        self.derived["report-tables"] = (True, so.strip(), cmd, problem)
        for rel in glob.glob(os.path.join(tables, "**", "*"), recursive=True):
            if os.path.isfile(rel):
                with open(rel, "rb") as f:
                    self.files["tables/" + os.path.relpath(rel, tables)] = f.read()

    # --------------------------------------------------------------------------------------------------------------------- the readers
    def make_derived(self, rep):
        for d in self.m.derives:
            ident = d["id"]
            if ident in HANDLED:
                continue
            sweeps = d["sweeps"]
            ran = [s for s in sweeps if s in self.present]
            reader = d["reader"]
            args = list(d["args"])
            if sweeps and not ran:
                self.derived[ident] = (False, "not run: no sweep of %s ran in this directory" % ", ".join(sweeps), "", None)
                continue
            if reader == "tools/profile/profile.py" or reader == "tools/profile/flamegraph.py":
                jobs = sorted(p for p in glob.glob(os.path.join(self.data, "profiles", "*")) if os.path.isdir(p))
                if not jobs:
                    self.derived[ident] = (False, "not run: no profile job in this directory", "", None)
                    continue
                if reader.endswith("profile.py"):
                    argv = [PY, os.path.join(ROOT, reader), "rates"] + [j for j in jobs if os.path.isfile(os.path.join(j, "profile.json"))]
                else:
                    argv = [PY, os.path.join(ROOT, reader), "--check", os.path.join(self.data, "profiles")]
                shown_args = args
            else:
                if sweeps:
                    args = [a for a in args if a not in sweeps or a in ran]
                argv = [PY, os.path.join(ROOT, reader)] + [subst(a, self.data, rep) for a in args]
                shown_args = args
                if reader == OWN_READER:
                    sub = args[0]
                    if sub == "crossovers":
                        argv += ["--sweeps", ",".join(ran)]
                        shown_args = args + ["--sweeps", ",".join(ran)]
                    if sub in ("flags", "ranking", "hypotheses", "crossovers", "drift"):
                        if sub == "flags":
                            argv += ["--data", self.data]
                        if sub == "ranking":
                            argv += ["--data", self.data, "--rule-notes"]
                        if sub == "hypotheses":
                            argv += ["--profiles", os.path.join(self.data, "profiles")]
                        if sub in ("flags", "hypotheses", "crossovers", "drift") and self.has_noise:
                            argv += ["--noise", os.path.join(rep, "noise.json")]
                        if self.orientation:
                            argv += ["--orientation"]
            if reader == "tools/bench/report.py":
                continue
            rc, so, se = run(argv, self.data, rep)
            cmd = command_text(reader, [a.replace("{DATA}", "<DATA>").replace("{D}", "<DATA>/runs").replace("{P}", "<DATA>/profiles").replace("{N}", "<DATA>/noise")
                                        .replace("{R}", "<DATA>/report") for a in shown_args])
            if reader == "tools/profile/profile.py":
                cmd = "python3 tools/profile/profile.py rates <DATA>/profiles/*"
            if rc != 0:
                self.problems.append(("DERIVE", "%s: exit %d: %s" % (ident, rc, " | ".join((se or so).strip().splitlines()[:2]))))
            self.derived[ident] = (True, so, cmd, (se or so).strip() if rc != 0 else None)
        for ident, (ran, text, cmd, problem) in sorted(self.derived.items()):
            if ident == "report-tables":
                continue
            d = self.derive_entry(ident)
            head = ["# %s" % ident, "", "label: %s" % self.label, "", "stages: %s" % (", ".join(d.get("stages", [])) or "-"), "sections: %s" % (", ".join(d.get("sections", [])) or "-")]
            if d.get("note"):
                head += ["", d["note"]]
            head += [""]
            if not ran:
                body = head + ["Not produced: %s." % text, ""]
            else:
                body = head + ["command: `%s`" % cmd, ""] + ([("FAILED: %s" % problem), ""] if problem else []) + [text.rstrip("\n"), ""]
            self.add("derived/%s.md" % ident, "\n".join(body))

    # --------------------------------------------------------------------------------------------------------------------- the notes
    def make_notes(self):
        malformed = []
        try:
            self.meta, self.notes = notes.load(self.ann_dir)
        except notes.NotesError as e:
            self.meta, self.notes = {"references": []}, []
            malformed = ["ANNOTATION malformed: " + line for line in e.errors]
        ok, why = notes.scope_of(self.doc, self.meta)
        self.scope = (ok, why)
        facts = self.facts()
        self.evaluated = notes.evaluate(self.notes, facts, ok, why)
        self.ann_problems = malformed + notes.problems(self.evaluated)

    def facts(self, rep=None):
        noise = None
        path = os.path.join(rep or self._rep, "noise.json") if self.has_noise else None
        if path and os.path.exists(path):
            try:
                noise = nz.load(path)
            except nz.NoiseError:
                noise = None
        return notes.Facts(self.runs_dir, self.orientation, noise, [s["id"] for s in self.m.sections], notes.findings_state())

    # --------------------------------------------------------------------------------------------------------------------- check
    def check_text(self):
        eff = suite_data.effective_manifest(self.m, self.doc.get("auto_items"))
        files = suite_data.files_for_check(eff, self.doc, self.data)
        text, rc = sm.format_check(eff, self.doc, self.label, "<DATA>", files, annotation_problems=self.ann_problems)
        return text, rc

    # --------------------------------------------------------------------------------------------------------------------- sections
    def sweep_csv(self, sweep):
        raw = self.files.get("tables/%s.csv" % sweep)
        if raw is None:
            return None
        return list(csv.DictReader(io.StringIO(raw.decode())))

    def compare_csv(self, sweep):
        raw = self.files.get("tables/%s.compare.csv" % sweep)
        return list(csv.DictReader(io.StringIO(raw.decode()))) if raw else []

    def pivot(self, sweep, section):
        rows = self.sweep_csv(sweep)
        if not rows:
            return ["No numbers: `tables/%s.csv` is not in this report." % sweep, ""]
        primary = rows[0]["primary"]
        variants = sorted({r["variant"] for r in rows})
        values = []
        for r in rows:
            if r["value"] not in values:
                values.append(r["value"])
        by = {(r["variant"], r["value"]): r for r in rows}
        out = ["### `%s`" % sweep, "",
               "Class `%s`, varied parameter `%s`, primary metric `%s`; every cell is the median of the counted repeats (spread: range over median) read from `tables/%s.csv`. "
               "Re-take: `python3 tools/bench/run.py %s --runs-dir <DATA>/runs`, then `python3 tools/bench/report.py <DATA>/runs --sweep %s --out <DATA>/report/tables%s`. "
               "Full page: [tables/%s.md](../tables/%s.md)." % (
                   rows[0]["class"], rows[0]["parameter"], primary, sweep, sweep, sweep, " --orientation" if self.orientation else "", sweep, sweep), "",
               "| %s | %s |" % (rows[0]["parameter"], " | ".join(variants)), "| --- |%s" % (" --- |" * len(variants))]
        for v in values:
            cells = []
            for var in variants:
                r = by.get((var, v))
                if r is None or r["primary_median"] == "":
                    cells.append("-" if r is None else "no numbers")
                    continue
                sp = r["spread_range_over_median"]
                cell = "%s (%s)" % (num(r["primary_median"]), "%.1f%%" % (100 * float(sp)) if sp not in ("", None) else "-")
                cells.append(cell)
                self.sources.append({"section": section, "sweep": sweep, "variant": var, "value": v, "column": "primary_median", "text": num(r["primary_median"])})
            out.append("| %s | %s |" % (v, " | ".join(cells)))
        out.append("")
        cmp_rows = self.compare_csv(sweep)
        if cmp_rows:
            refs = sorted({r["reference"] for r in cmp_rows})
            cvars = sorted({r["variant"] for r in cmp_rows})
            cby = {(r["variant"], r["value"]): r for r in cmp_rows}
            out += ["Ratio of each variant's median to `%s` at the same value (`=` marks a ratio within the noise bound of the point, %s; the bound is in `tables/%s.compare.csv`):" % (
                ", ".join(refs), "the larger of the class's and the listed points'", sweep), "",
                    "| %s | %s |" % (rows[0]["parameter"], " | ".join(cvars)), "| --- |%s" % (" --- |" * len(cvars))]
            for v in values:
                cells = []
                for var in cvars:
                    r = cby.get((var, v))
                    cells.append("-" if r is None else "%.3f%s" % (float(r["ratio"]), " =" if r["within_noise"] == "yes" else ""))
                    if r is not None:
                        self.sources.append({"section": section, "sweep": sweep, "variant": var, "value": v, "column": "ratio", "text": "%.3f" % float(r["ratio"])})
                out.append("| %s | %s |" % (v, " | ".join(cells)))
            out.append("")
        return out

    def section_order(self):
        return [s["id"] for s in self.m.sections]

    def first_section(self, sections):
        order = self.section_order()
        mine = [s for s in order if s in sections and s not in ("state", "noise", "drift")]
        return mine[0] if mine else None

    def sweeps_for(self, section):
        out = []
        for i in self.m.items:
            if i["kind"] != "sweep":
                continue
            if self.first_section(i.get("sections", [])) != section:
                continue
            for r in i["runs"]:
                if r.get("dir", "runs") == "runs" and r["sweep"] in self.present and r["sweep"] not in out:
                    out.append(r["sweep"])
        return out

    def derived_for(self, section):
        out, also = [], []
        for d in self.m.derives:
            if d["id"] in HANDLED or d["id"] in ("profile-rates", "profile-pictures") and section != "profiles":
                continue
            secs = d.get("sections", [])
            if section not in secs:
                continue
            (out if self.first_section(secs) == section or (section in ("state", "noise", "drift") and secs[0] == section) else also).append(d)
        return out, also

    def section_text(self, s):
        sid, title = s["id"], s["title"]
        out = ["# %s" % title, "", "Label of every number: **%s**. Stage pages this section corresponds to: %s." % (self.label, ", ".join(s.get("pages", [])) or "none (a part of the suite's own report)"), ""]
        builder = getattr(self, "sec_" + sid, None)
        notes_here = notes.notes_of(self.evaluated, section=sid)
        if notes_here:
            out += ["## Analysis (curated, written against the baseline build)", ""]
            for n, st, why in notes_here:
                out += [notes.block(n, st, why)]
        out += builder() if builder else []
        if sid not in ("state", "env", "noise", "drift", "hypotheses", "limits", "notrun"):
            out += self.generic(sid)
        return "\n".join(out).rstrip("\n") + "\n"

    def embed(self, d):
        ident = d["id"]
        ran, text, cmd, problem = self.derived.get(ident, (False, "not produced", "", None))
        out = ["### %s" % ident, ""]
        if not ran:
            return out + ["Not produced: %s." % text, ""]
        out += ["Command: `%s`. Output: [derived/%s.md](../derived/%s.md)." % (cmd, ident, ident), ""]
        if problem:
            out += ["**FAILED:** %s" % problem, ""]
        out += [demote(text.rstrip("\n"), 2), ""]
        return out

    def generic(self, sid):
        out = []
        sweeps = self.sweeps_for(sid)
        if sweeps:
            out += ["## Tables of the sweeps", ""]
            for sw in sweeps:
                out += self.pivot(sw, sid)
                for n, st, why in notes.notes_of_sweep(self.evaluated, sw):
                    out += [notes.block(n, st, why)]
        elif self.section_order():
            out += ["No sweep of this section ran in this directory (the not-run list says why).", ""]
        mine, also = self.derived_for(sid)
        if mine:
            out += ["## Readers over the runs", ""]
            for d in mine:
                out += self.embed(d)
        if also:
            out += ["Also read here, printed once in the section that lists them first: %s." % ", ".join("[derived/%s.md](../derived/%s.md)" % (d["id"], d["id"]) for d in also), ""]
        return out

    def jobs_row(self):
        doc = self.doc
        return "| jobs | %d: items taken at the same time, each on CPUs of its own (lanes: %s); every run of a lane is flagged `parallel_override`: never a result |" % (
            doc["jobs"], "; ".join(",".join(str(c) for c in lane) for lane in doc.get("lanes", [])))

    def validation_off(self):
        """The ids of the validation checks this directory records as `not run (off by default)`."""
        return [i["id"] for i in self.m.items if i["kind"] == "validate" and (self.doc["items"].get(i["id"]) or {}).get("outcome") == sm.NOT_RUN_OFF]

    def validation_row(self):
        """The row of the state section that says whether the harness's own checks were taken: the reader must see that the environment was not judged when they were not."""
        checks = [i["id"] for i in self.m.items if i["kind"] == "validate"]
        off = self.validation_off()
        ran = [i for i in checks if (self.doc["items"].get(i) or {}).get("outcome") == sm.RAN]
        if off:
            return "| validation of the harness | **not taken**: %d of %d checks `not run (off by default: --with-validate)`, %d ran; %s |" % (len(off), len(checks), len(ran), sm.SWITCH_WHAT["validate"])
        if len(ran) == len(checks):
            return "| validation of the harness | taken: all %d checks ran (their outcomes are in the check of the data directory below) |" % len(checks)
        if ran:
            return "| validation of the harness | partly taken: %d of %d checks ran, the others are not selected in this directory |" % (len(ran), len(checks))
        return "| validation of the harness | **not taken**: none of the %d checks ran in this directory (not selected) |" % len(checks)

    # the sections that are not tables of sweeps
    def sec_state(self):
        b, doc = self.doc["build"], self.doc
        pre = (doc.get("preflight") or {}).get("state", {})
        ref = b.get("reference")
        out = ["## The run", "", "| what | value |", "| --- | --- |",
               "| label of every number | %s |" % self.label,
               "| profile of the suite | %s |" % doc["profile"],
               ] + (["| scale of the suite | quick: shortened runs, never results (the runner's quick override; the noise bound is not derived) |"] if doc.get("scale") == "quick" else []) + [
               ] + ([self.jobs_row()] if doc.get("jobs", 1) > 1 else []) + [
               "| variants | %s |" % (", ".join(doc["variants"]) or "all"),
               "| build under test | %s, commit `%s`%s |" % (doc.get("build_label", "?"), b["commit"][:12], ", dirty" if b.get("dirty") else ""),
               "| reference build | %s |" % (("`%s`, library tree %s" % (ref["commit"][:12], "unchanged" if ref.get("library_tree_same") else "DIFFERS")) if ref else "none recorded (`--reference`)"),
               "| compiler, flags | %s; %s |" % (b.get("compiler") or "?", (" ".join(b["flags"]) if isinstance(b.get("flags"), list) else b.get("flags")) or "?"),
               "| manifest | `%s` |" % doc["manifest_hash"][:12],
               self.validation_row(),
               "| host at the start | mains power %s, platform profile %s, governor %s, turbo %s |" % (
                   "yes" if pre.get("ac") else "no", pre.get("profile", "?"), pre.get("governor", "?"), pre.get("turbo", "?")), ""]
        outcomes = {}
        for i in self.m.items:
            o = (doc["items"].get(i["id"]) or {}).get("outcome", "no outcome")
            outcomes[o] = outcomes.get(o, 0) + 1
        out += ["Items: " + ", ".join("%d %s" % (n, k) for k, n in sorted(outcomes.items())) + ".", ""]
        out += ["## The state of the runs of each sweep", "",
                "The fingerprint of the counted runs, by sweep (`tables/<sweep>.csv`, columns `fingerprint`, `commit`): no row pools two states.", "",
                "| sweep | states of the runs | commits |", "| --- | --- | --- |"]
        for sw in self.present:
            rows = self.sweep_csv(sw) or []
            states, commits = set(), set()
            for r in rows:
                fp = r.get("fingerprint", "")
                gov = next((x.strip() for x in fp.split(";") if x.strip().startswith("governor")), "")
                prof = next((x.strip() for x in fp.split(";") if x.strip().startswith("power profile")), "")
                if fp:
                    states.add("%s; %s" % (prof, gov))
                if r.get("commit"):
                    commits.add(r["commit"])
            out.append("| %s | %s | %s |" % (sw, " / ".join(sorted(states)) or "no counted run", ", ".join(sorted(commits)) or "-"))
        out += ["", "## The check of the data directory", "", "```", self.check_text()[0].rstrip("\n"), "```", ""]
        return out

    def sec_env(self):
        out = ["## Captures of the host", ""]
        caps = sorted(glob.glob(os.path.join(self.data, "env", "*.txt")))
        if not caps:
            out += ["No capture in this directory.", ""]
        for c in caps:
            with open(c) as f:
                lines = f.read().rstrip("\n").split("\n")
            out += ["### %s" % os.path.basename(c)[:-4], "", "From `env/%s` (first 30 lines)." % os.path.basename(c), "", "```"] + [l.replace(self.data, "<DATA>") for l in lines[:30]]
            if len(lines) > 30:
                out.append("... %d more lines in the file" % (len(lines) - 30))
            out += ["```", ""]
        out += ["## The validation of the harness", ""]
        off = self.validation_off()
        if off:
            out += ["Not run: %s `not run (off by default: --with-validate)`. %s Take them in this directory with `run --resume DATA --with-validate`." % (
                ", ".join("`%s`" % i for i in off), sm.SWITCH_WHAT["validate"][0].upper() + sm.SWITCH_WHAT["validate"][1:] + "."), ""]
        vals = sorted(glob.glob(os.path.join(self.data, "validate", "*.txt")))
        if not vals and not off:
            out += ["No validation output in this directory.", ""]
        for v in vals:
            with open(v) as f:
                first = [l for l in f.read().split("\n") if l.strip()][:3]
            out += ["* `validate/%s`: %s" % (os.path.basename(v), " / ".join(first) or "(empty)")]
        out.append("")
        ev = os.path.join(self.data, "probes", "eviction.md")
        if os.path.exists(ev):
            with open(ev) as f:
                out += ["## The eviction probe", "", demote(f.read().rstrip("\n"), 2), ""]
        mine, also = self.derived_for("env")
        for d in mine:
            out += self.embed(d)
        return out

    def sec_noise(self):
        out = ["## The noise bound", "", self.noise_note or "not derived", ""]
        path = os.path.join(self._rep, "noise.json")
        if self.has_noise and os.path.exists(path):
            with open(path) as f:
                doc = json.load(f)
            d = self.derived["noise-bound"]
            out += ["Command: `%s`. File: [noise.json](../noise.json). State of the takes: %s." % (d[2], doc["state"]), "",
                    "| class | bound | points | spread p95 | drift p95 | drifts |", "| --- | --- | --- | --- | --- | --- |"]
            for k in nz.CLASSES:
                c = doc["classes"][k]
                out.append("| %s | %g %% | %d | %s %% | %s %% | %d |" % (k, c["bound_percent"], c["points"], c["spread_p95_percent"], c["drift_p95_percent"], c["drifts"]))
            cf = doc["confirmation"]
            out += ["", "Confirmation (%d take): %d of %d shared points within their bound%s." % (cf["takes"], cf["within_bound"], cf["pairs"], "" if not cf["exceeding"] else "; outside: " + ", ".join(
                "%s/%s/%s %.1f %%" % (e["sweep"], e["variant"], e["value"], e["difference_percent"]) for e in cf["exceeding"])), ""]
            if doc["points"]:
                out += ["Points noisier than their class:", "", "| sweep | variant | value | bound | note |", "| --- | --- | --- | --- | --- |"]
                for p in doc["points"]:
                    out.append("| %s | %s | %s | %g %% | %s |" % (p["sweep"], p["variant"], p["value"], p["bound_percent"], p["note"]))
                out.append("")
            out += ["Method: " + doc["method"], ""]
        else:
            out += ["Every \"within noise\" of this report then uses the sweeps' own spread limit (stated beside each one); give a bound with `--noise FILE`.", ""]
        return out

    def sec_drift(self):
        out = []
        for ident in ("drift-guard", "anomaly-flags"):
            out += self.embed(self.derive_entry(ident))
        return out

    def sec_hypotheses(self):
        return self.embed(self.derive_entry("hypotheses"))

    def sec_limits(self):
        out = ["## The findings the report stands on", ""]
        fnotes = [(n, s, t) for n, s, t in self.evaluated if s != notes.HIDDEN and "finding" in n]
        if not fnotes:
            out += ["No finding note is shown for this directory (see annotations.md).", ""]
        for n, st, why in fnotes:
            out += [notes.block(n, st, why)]
        for ident in ("unfinished-loss",):
            d = self.derive_entry(ident)
            if self.derived.get(ident, (False,))[0]:
                out += self.embed(d)
        out += ["The runs left out of the numbers and the anomaly flags are in the section `drift` ([derived/anomaly-flags.md](../derived/anomaly-flags.md)).", ""]
        return out

    def sec_profiles(self):
        out = []
        mine, also = self.derived_for("profiles")
        for d in mine:
            out += self.embed(d)
        return out

    def sec_notrun(self):
        text, rc = self.check_text()
        out = ["## Items that did not run, with the command that takes them", ""]
        notrun = []
        eff = suite_data.effective_manifest(self.m, self.doc.get("auto_items"))
        for i in eff.items:
            st = self.doc["items"].get(i["id"], {})
            if str(st.get("outcome", "")).startswith("not run"):
                notrun.append((i, st))
        if notrun:
            out += ["| item | outcome | command |", "| --- | --- | --- |"]
            for i, st in notrun:
                out.append("| `%s` | %s | `%s` |" % (i["id"], st.get("text", st["outcome"]), sm.retake_command(i, self.doc.get("scale", "full")).replace("<DATA>", "<DATA>") or "-"))
            out.append("")
            steps = []
            for i, st in notrun:
                for n in i.get("needs", []):
                    s = next((x for x in self.m.root_steps if x["id"] == n), None)
                    if s and s not in steps:
                        steps.append(s)
            if steps:
                out += ["What the owner runs (the suite never runs a root command):", ""]
                for s in steps:
                    out.append("* `%s` [%s]: %s" % (" ; ".join(s["commands"]), ", ".join(s["ledger"]), s["enables"]))
                out.append("")
        else:
            out += ["Every selected item ran.", ""]
        out += ["## What is not in the suite", "", "| id | why | by hand |", "| --- | --- | --- |"]
        for o in self.m.outs:
            out.append("| %s | %s | `%s` |" % (o["id"], o["reason"], o["command"]))
        out += ["", "## How every number is re-taken", "",
                "Every number of the section pages is read from `tables/<sweep>.csv` (the page of the sweep says how: the sweep's command, then the report command) or from a reader whose command is printed above its output; "
                "the readers are these `[[derive]]` entries of `tools/bench/suite.toml`:", "", "| derive | command |", "| --- | --- |"]
        for d in self.m.derives:
            ran, _t, cmd, _p = self.derived.get(d["id"], (False, "", "", None))
            out.append("| `%s` | %s |" % (d["id"], "`%s`" % cmd if ran and cmd else "not produced here"))
        out += ["", "The sweeps and the other items: `python3 tools/bench/suite.py plan` prints each item's command; the whole report again: `python3 tools/bench/suite.py report <DATA>` (`--check` compares byte for byte).", ""]
        return out

    # --------------------------------------------------------------------------------------------------------------------- assembly
    def assemble(self, rep):
        self._rep = rep
        self.make_noise(rep)
        self.make_tables(rep)
        if self.has_noise:
            with open(os.path.join(rep, "noise.json"), "rb") as f:
                self.files["noise.json"] = f.read()
        self.make_derived(rep)
        self.make_notes()
        check_text, rc = self.check_text()
        sections = {}
        for s in self.m.sections:
            sections[s["id"]] = self.section_text(s)
            self.add("sections/%s.md" % s["id"], sections[s["id"]])
        head = ["# Benchmark suite report", "", "Label of every number: **%s**." % self.label, ""]
        head += ["Data directory: `<DATA>` (suite `%s`, manifest `%s`, profile %s%s, build %s `%s`). This report is generated by `python3 tools/bench/suite.py report <DATA>` from that directory only: "
                 "the same directory gives the same bytes (`report --check`)." % (self.m.name, self.doc["manifest_hash"][:12], self.doc["profile"], (", scale quick" if self.doc.get("scale") == "quick" else "") + (", jobs %d" % self.doc["jobs"] if self.doc.get("jobs", 1) > 1 else ""), self.doc.get("build_label", "?"), self.doc["build"]["commit"][:12]), ""]
        head += ["Check of the data directory: **%s** (%s)." % ("FAIL" if rc else "ok", "%d problem(s)" % sum(1 for l in check_text.split("\n") if l.startswith("  ") and l.strip().split(" ")[0].isupper()) if rc else "no problem"), ""]
        if self.problems:
            head += ["Problems of the report phase:", ""] + ["* %s: %s" % p for p in self.problems] + [""]
        head += ["Contents:", ""] + ["%d. [%s](sections/%s.md)" % (n, s["title"], s["id"]) for n, s in enumerate(self.m.sections, 1)] + [""]
        head += ["Files: `sections/` (one page per section), `tables/` (the report of `tools/bench/report.py`: a page, `.csv`, `.runs.csv`, `.compare.csv` per sweep, plots with their sources), `derived/` (one file per reader), "
                 "`noise.json`, `ranking.md`, `annotations.md`, `sources.json`.", ""]
        # the links of a section page are written for sections/<id>.md; one level up, in report.md, `../` is dropped
        body = [demote(sections[s["id"]]).replace("](../", "](") for s in self.m.sections]
        full = "\n".join(head) + "\n" + "\n---\n\n".join(body)
        # headings: a section's "# title" becomes "## title" in the one document
        self.add("report.md", full)
        ranking = self.derived.get("bottleneck-ranking")
        self.add("ranking.md", ("# Ranking\n\nLabel: %s\n\n" % self.label) + (demote(ranking[1], 1) if ranking and ranking[0] else "Not produced: no profile job in this directory.\n"))
        page = notes.annotations_page(self.evaluated, self.scope[0], self.scope[1], self.meta)
        head, _, rest = page.partition("\n")
        self.add("annotations.md", "%s\n\nLabel of every number: **%s**." % (head, self.label) + rest)
        self.add(SOURCES, json.dumps(sorted(self.sources, key=lambda s: (s["section"], s["sweep"], s["variant"], s["value"], s["column"])), indent=1) + "\n")
        self.add(FILES, "\n".join(sorted(set(self.files) | {FILES})) + "\n")
        return rc


def build_into(data, manifest, ann_dir=None, noise_file=None, rep=None):
    """(Build, scratch folder): the whole report made under a scratch folder (the caller removes it)."""
    b = Build(data, manifest, ann_dir, noise_file)
    tmp = tempfile.mkdtemp(prefix="suite-report-")
    rep = os.path.join(tmp, "report")
    os.makedirs(rep)
    b.assemble(rep)
    return b, tmp


def write_report(b, out):
    if os.path.isdir(out):
        shutil.rmtree(out)
    for rel, data in sorted(b.files.items()):
        p = os.path.join(out, rel)
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, "wb") as f:
            f.write(data)


def compare_report(b, out, tmp):
    """[message] for every way `out` differs from the report just made. The tables are held by `tools/bench/report.py --check` (a picture is held to
    its source where matplotlib is absent, and one drawn by a different version is said)."""
    bad = []
    for rel, data in sorted(b.files.items()):
        if rel.startswith("tables/") and rel.endswith(".svg"):
            continue
        have = None
        try:
            with open(os.path.join(out, rel), "rb") as f:
                have = f.read()
        except OSError:
            pass
        if have is None:
            bad.append("%s: missing" % rel)
        elif have != data:
            bad.append("%s: differs" % rel)
    listed = None
    try:
        with open(os.path.join(out, FILES)) as f:
            listed = f.read().split()
    except OSError:
        pass
    for rel in listed or []:
        if rel not in b.files:
            bad.append("%s: written by an earlier report, no longer produced" % rel)
    for dirpath, _d, names in os.walk(out):
        for n in names:
            rel = os.path.relpath(os.path.join(dirpath, n), out)
            if rel not in b.files and not (rel.startswith("tables/") and rel.endswith(".svg")):
                bad.append("%s: not part of this report" % rel)
    # the pictures and the tables again, by the tool that wrote them
    if os.path.isdir(os.path.join(out, "tables")) and b.present:
        extra = (["--orientation"] if b.orientation else []) + (["--noise", os.path.join(tmp, "report", "noise.json")] if b.has_noise else [])
        p = subprocess.run([PY, os.path.join(ROOT, "tools", "bench", "report.py"), b.runs_dir, "--out", os.path.join(out, "tables"), "--check"] + extra, cwd=ROOT,
                           capture_output=True, text=True)
        if p.returncode != 0:
            bad += ["tables/%s" % l.replace("report.py: ", "") for l in p.stderr.strip().splitlines() if l.strip()] or ["tables/: tools/bench/report.py --check failed"]
    return list(dict.fromkeys(bad))


def source_problems(report_dir):
    """['SOURCE ...'] for every generated number of the section pages that has no source row in `tables/` (or whose row says something else)."""
    path = os.path.join(report_dir, SOURCES)
    if not os.path.isfile(path):
        return []
    with open(path) as f:
        sources = json.load(f)
    out, cache = [], {}

    def rows_of(sweep, ratio):
        key = (sweep, ratio)
        if key not in cache:
            try:
                with open(os.path.join(report_dir, "tables", sweep + (".compare.csv" if ratio else ".csv")), newline="") as f:
                    cache[key] = list(csv.DictReader(f))
            except OSError:
                cache[key] = None
        return cache[key]
    for s in sources:
        ratio = s["column"] == "ratio"
        rows = rows_of(s["sweep"], ratio)
        row = next((r for r in rows or [] if r["variant"] == s["variant"] and r["value"] == s["value"]), None)
        where = "`%s/%s/%s`" % (s["sweep"], s["variant"], s["value"])
        if row is None:
            out.append("SOURCE %s: the number %s of %s has no row in tables/%s" % (s["section"], s["text"], where, s["sweep"]))
            continue
        now = "%.3f" % float(row["ratio"]) if ratio else num(row["primary_median"])
        if now != s["text"]:
            out.append("SOURCE %s: %s prints %s, tables/%s has %s" % (s["section"], where, s["text"], s["sweep"], now))
    return out
