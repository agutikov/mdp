# MDP — standing rules for the agent

Rules, locations and commands only: never a log, a count or a measurement
(status is `plans/STATUS.md`). The owner's preferences go to agent memory with
the reason and how to apply them; the owner's rulings go to `plans/rulings.md`.
What the code or git already records is written nowhere else.

## Three things, one dependency direction

- **Product**: `include/`, `src/`, `tests/`, `README.md`, `docs/`. Describes
  only its current state. It never names or links the process: no plan ids
  (`M0`, `P1-S2`), decision ids (`Q-…`), owner-ledger ids (`O-…`), stage names,
  dates, or the path `plans/`. The "release voice" check (`tools/release_voice.sh`)
  fails the gate on such lines.
- **Process**: `plans/`, `CLAUDE.md`, gate and CI scripts, `tools/`
  (benchmark and gate tooling). It reads the product.
- **Applications** built on MDP (Ceph messenger etc.) are separate projects.
  The library reads no application vocabulary; synthetic traffic lives in
  `src/peer/` (`tools/check_no_traffic_generation.sh`).

## Locations

| What | Where |
| --- | --- |
| Library public headers | `include/mdp/context.h`, `config.h`, `messages.h`, `stats.h` |
| Stats schema (generated, never hand-edited) | `docs/stats-schema.json` ← `tools/gen_stats_schema.py` |
| Library source | `src/mdp/` |
| Peer summary schema and field table (generated, never hand-edited) | `docs/peer-summary-schema.json`, `docs/peer-summary.md` ← `tools/gen_peer_schema.py` |
| Architecture pictures: `dot`/PlantUML sources, stamped SVG renderings and inventory page (renderings and `docs/architecture/inventory.md` generated, never hand-edited) | `docs/architecture/`, `tools/architecture_inventory.txt` ← `tools/gen_diagrams.py` (also the sketches of split architectures under `plans/`); self-test `tests/diagrams/` |
| Config keys doc (generated, never hand-edited) | `docs/config-keys.md` ← `tools/gen_config_docs.py` |
| Benchmark / test peer (owns all synthetic traffic) | `src/peer/` → binary `mdp_peer` |
| Profile jobs (one command per configuration: `perf stat`/`perf record` per thread, `/proc` CPU and context switches, allocation counts, `strace` counts; raw data and the command line in a folder; flame graphs as stamped SVG) | `tools/profile/profile.py` (`list`, `run NAME`, `render NAME`), configurations `tools/profile/configs.toml`, renderer `tools/profile/flamegraph.py` (`--check` in the gate); small derived files `results/profiles/NAME/`, raw `runs/profiles/` (git-ignored); self-test `tests/profile/` |
| Run verdicts (every rule written once; exit status and goodput label derive from it) | `src/peer/verdicts.{h,cc}`; post-run checker `tools/verify_run.py`; schema and field list (generated, never hand-edited) `docs/verdict-schema.json`, `docs/metrics/verdict-fields.md` ← `tools/gen_verdict_docs.py`; definitions `docs/metrics/13-verdicts.md` |
| Mutations of the verification tests (test build only, never in the default build) | `src/mdp/mutation.h`, `src/peer/mutation.h`, `tests/mutation/`, `tools/check_no_mutations.sh` |
| Process and kernel collectors, environment fingerprint (P3 imports `fingerprint.py`) | `tools/collect/`, self-tests `tests/collect/` |
| Counting `operator new` (test build only; `-Dcount_allocs=true`) | `tests/count_new.h`, `tests/collect/count_allocs_preload.cc` |
| Review checks of the sources: clang-tidy configuration (every disabled check with its reason), runner, the lists of checks that still have findings, unused-symbol check; the compiler warning sets are `src_warnings_*` of `meson.build` | `.clang-tidy`, `tools/review.py`, `tools/review.toml`, `tools/check_unused_symbols.py`; self-test `tests/review/` |
| Reference every mode is held to (ideal reliable channel, brute force) | `tests/oracle/oracle.h` |
| Examples (public headers only) | `examples/` |
| Owner's ideas (authoritative on intent, keep quotes) | `plans/ideas/` |
| Owner's rulings, in their words (binding, `R-n`) | `plans/rulings.md` |
| Legacy note still to be absorbed into plans | `peer.txt` (owner's protocol note, kept) |
| Plan tree (milestone → phase → stage) | `plans/` — start at `plans/README.md` |
| Status | `plans/STATUS.md` |
| Decisions (final answers, sticky `Q-NNN`) | `plans/decisions/` |
| Questions waiting for the owner (sticky `O-NNN`) | `plans/owner-ledger.md` |
| Findings / wrong-answer register, regressions | `plans/m0-poc/findings/`, `findings/regressions.md` |
| Witnesses and probes against the original | `tools/witnesses/F-NNN` |
| Later milestones, briefly | `plans/roadmap.md` |

## Commands

```
meson setup build            # first time; release by default; C++23, needs Asio (libasio-dev), spdlog (libspdlog-dev), CLI11 (libcli11-dev), Glaze (libglaze-dev)
ninja -C build               # build
build/src/peer/mdp_peer --help   # flags; docs/peer.md
./run_tests.sh               # the gate: build, format, tests, ASan/UBSan, TSan, release voice, generators
meson test -C build --suite heavy   # heavier sweeps, by name, not per commit
tools/review.py all          # review checks of src/ include/: warnings (g++, clang++), clang-tidy, cppcheck, unused symbols; one by one by name; --gate is what the gate holds
tools/build_original.sh      # builds the mdp-original tag in build/original; prints its mdp_peer path (BUILDTYPE=release for benchmarks)
tools/bench_build.sh         # benchmark build of the tree (BUILDTYPE, default release) in build/bench-*; prints its mdp_peer path
meson setup build/mutation -Dmutations=true && meson test -C build/mutation mutation   # each mutation caught by its verdict
tools/verify_run.py A.verdicts.json B.verdicts.json   # verdicts of a run written by mdp_peer --verdicts; exit 0 eligible, 1 not, 2 invalid
tools/compare_original/run.py --repeats 3   # original vs current, pinned, release; profile.py for perf per thread
./run_benchmarks.sh plan|preflight|run|check   # the benchmark suite (R-27; plans/m0-poc/p4-baseline/suite-design.md); `run --profile smoke` is the gate's test, the full run is never a gate step
```

## Claims are enforceable

- A doc claim is true because a test, a gate step or a generator `--check`
  fails when it stops being true. An exact number carries the command that
  re-takes it or the test that pins it; a number that can carry neither is
  not written down.
- Generated files are never hand-edited: edit the generator, re-run, commit
  both in one commit. A new generator goes into `tools/generators.list`; the
  gate runs each with `--check`.
- "Settled" needs evidence: a behaviour is refuted only by a banked probe
  (`tools/witnesses/`), an absence by naming the check, a risk never by
  argument alone. An argument for leaving something alone holds only while
  its premise is enforced by something that fails when it stops being true.
- Prove a change right by invariance, not by diffing against old behaviour:
  two equivalent forms give the same answer (original vs current peer,
  shuffled/duplicated/dropped packets, drop probability 0 through
  `tools/udp_shim.py`, instance count, configuration).
- Every mode, configuration, loss pattern and optimization is held to one
  reference, `tests/oracle/oracle.h` (sets and hashes, no protocol
  knowledge). No two tools that report the same quantity may disagree.

## Decisions, rulings, questions

- **Decisions**: one file each in `plans/decisions/`, final answer only,
  sticky `Q-NNN`, never reused. Plans cite the bare id; the product never
  does. A superseded id that is still cited is rewritten to the one that now
  carries the decision.
- **The owner's rulings** are recorded in their own words and bind until the
  owner revises them. A default taken in the owner's absence stands until
  revised and is listed in the owner ledger so it can be reviewed. Any
  decision may be reopened on new findings.
- **Open questions** are work items in the plans
  (`plans/m0-poc/open_questions/`), cited by nothing in the product.
  Questions that wait for the owner are one ledger with sticky ids.
- **Findings are not requirements.** Never write a "must" into a stage brief
  from a finding; the ruling is the owner's.
- Out-of-scope discoveries are parked where they will be revisited (roadmap,
  ledger, `open_questions/`): shown, not acted on. P1 of the PoC changes no
  performance behaviour and preserves the original protocol, threading model
  and I/O backend (`Q-001`, `Q-002`); do not "improve" them in passing, file
  a finding instead.

## Plans

- **Nothing starts without the owner's word.** "Create a phase / plan" means
  write its plan files only. A closed phase stays closed.
- Milestone → phase → stage; layout and conventions in `plans/README.md`.
  Each level has a README (goal, scope, exit criteria); `findings/`,
  `open_questions/`, `evaluation/` hold one item per file, by topic.
- At a phase's close, open items move up to the milestone and closed ones go
  with the phase; at a milestone's close, open items go to the next one.
- A finished plan is deleted (it stays in `git log --diff-filter=D`) after
  every reference to it is re-aimed; only unfinished work stays under
  `plans/`. A milestone may declare that its phase folders stay until it ends
  (declared in `plans/README.md`).

## Design before building

- Before implementing a new wire format, packet kind, state machine, config
  key set or output format, show real examples with computed answers: worked
  packet sequences with the states they produce, sample output with its values
  (as `plans/m0-poc/open_questions/reliability-design.md` did).
- Each mode does the least work its question needs; expensive work (trace
  lines, heavy sweeps) runs only when asked.
- Configuration changes speed, never the answer: a key that declines to do
  something is allowed, one that changes what is delivered is not.
- Validation belongs to the representation: a datagram is checked once, where
  it is parsed, and handed on as validated; later code does not re-walk it.
- Where the protocol cannot be sure (e.g. a non-monotone input), detect, warn
  loudly, claim nothing: never silently refuse, never silently answer.
- No backward compatibility until the owner asks (one user, no old
  spellings). The original implementation is kept only as the git tag
  `mdp-original`, for baselines.
- Name things by what they are.

## Stages and commits

- A stage brief: goal, files in scope, exit criteria, and which sweeps run
  **after the last data/corpus edit**.
- A closed phase and every version the plans compare against get a local
  annotated tag (R-37); pushing tags is the owner's.
- A stage the owner has started runs to its exit criteria, one stage at a
  time, in a subagent/worktree on its own branch, merged back; plan and
  process edits commit directly on the working branch. Stop only for a real
  question. Outside a started stage, local commits only when asked.
- When another agent shares the tree: check `git diff --cached` and commit
  with explicit paths.
- **Wrong answers** are filed first: a register row in
  `plans/m0-poc/findings/` with a witness in `tools/witnesses/`, in its own
  commit. The fixing commit moves the row to `findings/regressions.md` and
  the witness into the test corpus (`tests/`). Re-examine ambiguity before the
  owner reads anything by hand.
- `build/` and `logs/` are git-ignored; so is anything a script rewrites
  (benchmark runs, renderings). Scripts, inputs, results and reports are
  committed.
- A phase run for review ends with a report: examples, renderings, runnable
  commands with their outputs.

## Gate, CI, measurement

- `./run_tests.sh` runs every per-commit step; `tools/check_gate.sh` fails if
  a CI workflow step is missing from it, so the gate is never a subset of CI.
- **CI verdicts never read a clock.** A timing assertion is never a gate test;
  it runs by name, only on a designated host. The per-commit tier stays near
  10 min (20 hard); heavier sweeps are the `heavy` suite.
- CI, when added, runs in a pinned image that installs nothing at job time;
  the image name carries the hash of its definition, and a pushed name is
  never reused.
- Cadence: one gate per batch of commits, on its last commit; the `heavy`
  suite after a large change; a docs-only change runs `tools/release_voice.sh`
  and the generators' `--check`.
- Benchmarks: measure only after checking power/governor and core placement.

## Documentation

- Three perspectives, in reading order in `docs/README.md` (a new page goes
  into its table): what and why (`protocol.md`, no code), user of the library
  or of `mdp_peer` (black box: `api.md`, `peer.md`, `statistics.md` and the
  generated pages), implementation (the documented sources and tests, where
  algorithms and tests are named).
- Diagrams are files (source + rendered picture stamped with the source
  hash), never inline blocks or ASCII art; formulas are TeX.
- A moved file takes every reference with it in the same commit. There is no
  link checker: grep the repo for the old path.
- Docs state the current state; a page that stops being true is rewritten or
  deleted, never bannered.

## Working with the owner

- Writes only inside this repo, `/tmp` scratch and `~/.claude*`. Anything else
  (system packages, `sudo`, `tc netem`, network namespaces, cpufreq/governor
  changes, sysctls) is **given to the owner as commands**, never run.
  Benchmark scripts that need root are written, not executed.
- The owner pushes. Never push, tag-and-push, publish, or offer to.
- No time estimates anywhere. Long output goes to a file with a short summary.
- "Continue" means relaunch at once on the same brief.
- Dense answers, a few substantive points, links as `path:line`.
