# MDP — standing rules for the agent

Rules, locations and commands only. No status, counts or measurements here
(status is `plans/STATUS.md`). Working approach: `../process-playbook.md`
(read it; this file only pins what is specific to this repo).

## Three things, one dependency direction

- **Product**: `include/`, `src/`, `tests/`, `README.md`, `docs/`. Describes
  only its current state. It never names or links the process: no plan ids
  (`M0`, `P1-S2`), decision ids (`Q-…`), owner-ledger ids (`O-…`), stage names,
  dates, or the path `plans/`. The "release voice" check (`tools/release_voice.sh`)
  fails the gate on such lines.
- **Process**: `plans/`, `CLAUDE.md`, gate and CI scripts, `tools/`
  (benchmark and gate tooling). It reads the product.
- **Applications** built on MDP (Ceph messenger etc.) are separate projects.

## Locations

| What | Where |
| --- | --- |
| Library public headers | `include/mdp/context.h`, `config.h`, `messages.h`, `stats.h` |
| Stats schema (generated, never hand-edited) | `docs/stats-schema.json` ← `tools/gen_stats_schema.py` |
| Library source | `src/mdp/` |
| Peer summary schema and field table (generated, never hand-edited) | `docs/peer-summary-schema.json`, `docs/peer-summary.md` ← `tools/gen_peer_schema.py` |
| Config keys doc (generated, never hand-edited) | `docs/config-keys.md` ← `tools/gen_config_docs.py` |
| Benchmark / test peer (owns all synthetic traffic) | `src/peer/` → binary `mdp_peer` |
| Examples (public headers only) | `examples/` |
| Owner's ideas (authoritative on intent, keep quotes) | `plans/ideas/` |
| Legacy note still to be absorbed into plans | `peer.txt` (owner's protocol note, kept) |
| Plan tree (milestone → phase → stage) | `plans/` — start at `plans/README.md` |
| Status | `plans/STATUS.md` |
| Decisions (final answers, sticky `Q-NNN`) | `plans/decisions/` |
| Questions waiting for the owner (sticky `O-NNN`) | `plans/owner-ledger.md` |
| Findings / wrong-answer register | `plans/m0-poc/findings/` |
| Later milestones, briefly | `plans/roadmap.md` |

## Commands

```
meson setup build            # first time; release by default; C++23, needs Asio (libasio-dev), spdlog (libspdlog-dev), CLI11 (libcli11-dev), Glaze (libglaze-dev)
ninja -C build               # build
build/src/peer/mdp_peer --help   # flags; docs/peer.md
./run_tests.sh               # the gate: build, format, tests, ASan/UBSan, TSan, release voice, generators
tools/build_original.sh      # builds the mdp-original tag in build/original; prints its mdp_peer path (BUILDTYPE=release for benchmarks)
tools/bench_build.sh         # benchmark build of the tree (BUILDTYPE, default release) in build/bench-*; prints its mdp_peer path
tools/compare_original/run.py --repeats 3   # original vs current, pinned, release; profile.py for perf per thread
```

`build/` and `logs/` are git-ignored; so is anything a script rewrites
(benchmark runs, renderings). Scripts, inputs, results and reports are committed.

## Rules specific to this repo

- **Nothing starts without the owner's word.** "Create a phase / plan" means
  write its plan files only. A closed phase stays closed.
- The owner pushes. Never push, tag-and-push, publish, or offer to.
  Local commits only when asked.
- Writes only inside this repo, `/tmp` scratch and `~/.claude*`. Anything else
  (system packages, `sudo`, `tc netem`, network namespaces, cpufreq/governor
  changes, sysctls) is **given to the owner as commands**, never run.
  Benchmark scripts that need root are written, not executed.
- P1 of the PoC changes no performance behaviour and preserves the original
  protocol, threading model and I/O backend (`Q-001`, `Q-002`). Do not
  "improve" them in passing; file a finding instead.
- Findings are not requirements. Never write a "must" into a stage brief from a
  finding; the ruling is the owner's. Wrong answers: register row with a
  witness in its own commit first, then the fix moves the row to a regression
  file and the witness into the test corpus, in the fixing commit.
- Prove a change right by invariance (two equivalent forms agree: original vs
  refactored peer, shuffled/duplicated/dropped packets, instance count), not by
  diffing against old behaviour.
- Configuration changes speed, never the answer. Where the protocol cannot be
  sure (e.g. a non-monotone input), detect, warn loudly, claim nothing.
- No backward compatibility until the owner asks (one user). The original
  implementation is kept only as the git tag created in P1-S0, for baselines.
- No time estimates anywhere. Long output goes to a file with a short summary.
- Benchmarks: measure only after checking power/governor and core placement;
  CI verdicts never read a clock.
- Dense answers, a few substantive points, links as `path:line`.
