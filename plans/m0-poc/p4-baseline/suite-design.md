# The benchmark suite: design (P4-S10, R-27)

The owner's word (R-27): one start point that runs every benchmark of S1 to S9 one after another, stores all data in files, then runs scripts that turn
the data into the final report. This page is the design the stages [S11](s11-suite-collection.md) (collection), [S12](s12-suite-processing.md) (processing),
[S13](s13-suite-proof.md) (proof) and [S14](s14-suite-close.md) (close) build. What exists after S10 is the manifest [tools/bench/suite.toml](../../../tools/bench/suite.toml) (a draft
the suite reads as it stands), its parser and the text of `plan`, `check` and `preflight` ([tools/bench/lib/suite_manifest.py](../../../tools/bench/lib/suite_manifest.py)),
the [inventory](suite-inventory.md) with the checks that hold the manifest against the sweep files, the profile configurations, `results/` and the
[baseline report](report.md) ([tools/bench/suite_inventory.py](../../../tools/bench/suite_inventory.py), a generator of the gate), and their self-test
([tools/selftest_suite_design.py](../../../tools/selftest_suite_design.py)). No measurement was taken and no runner code changed. S11 added the collection phase
(`preflight`, `plan`, `run`, `check`: [tools/bench/suite.py](../../../tools/bench/suite.py), `tools/bench/lib/suite_host.py`, `suite_data.py`, `suite_select.py`; the entry
[run_benchmarks.sh](../../../run_benchmarks.sh); the self-test [tests/bench/test_suite.py](../../../tests/bench/test_suite.py), a gate step), the runner's `--smoke` and `--read-back`
and `profile.py --configs`. S12 added the processing phase (`report`, `compare`, `all`: `tools/bench/lib/suite_report*.py`, the annotations `tools/bench/annotations/`, the self-test [tests/bench/test_suite_report.py](../../../tests/bench/test_suite_report.py), a gate step).

## 1. What the suite is

A process tool (`./run_benchmarks.sh` over `tools/bench/suite.py`). It calls what S1 to S9 used: the runner (`tools/bench/run.py`), the validation
(`tools/bench/validate/validate.py`), the profile jobs (`tools/profile/profile.py`), the probe (`tools/bench/eviction_probe.py`), the readers (`extras`, `stalls`, `overload`, `scaling`,
`recovery`, `unfinished`, `ceilings`, `noise`) and the report (`tools/bench/report.py`). It rewrites no measurement code. Two phases:

1. **Collection** (`run`): the items of the manifest, one at a time, in manifest order, nothing else heavy on the host; every item leaves files in one data directory. (`--jobs N` with the quick scale or the smoke profile runs independent items at the same time, section 11: never results.)
2. **Processing** (`report`): scripts over that directory only: the same bytes every time.

The suite never runs a root command and never changes the host (it prints the commands, `preflight`), never reads or writes a drive, and does not change `src/` or `include/`
(Q-001, Q-002: it measures the tree under test). It runs and labels on a host that is not in the confirmed state (O-108); it is not a gate step (the gate runs its `smoke` profile, CI never reads a clock).

## 2. Entry point, subcommands, exit statuses

`./run_benchmarks.sh [SUBCOMMAND] ...` is a one-line wrapper of `python3 tools/bench/suite.py` (like `./run_tests.sh`). With no subcommand: the usage (exit 2); `all` is `preflight`, `run`, `report`, in that order, on a new data directory.

| Subcommand | Does | Reads | Writes | Exit status |
| --- | --- | --- | --- | --- |
| `preflight` | reads (never changes) the state: mains power, platform profile, governor of the pinned CPUs, turbo, load, free disk under `runs/`, `kernel.perf_event_paranoid`, the programs (`perf`, `strace`, `iperf`, `taskset`, `setpriv`, `ip`, `tc`, `ethtool`), the build, the tree; for each item that `needs` a root step, the same read-back the runner makes (`run.py SWEEP --dry-run --read-back` on one run of the item's selection: it runs the read-only `check` commands of `tools/env` and prints "would be REFUSED" with the failing check; a need is met when no item that needs it would be refused; `perf` is the program and `kernel.perf_event_paranoid` at 2 or below, `perf-kernel` the sysctl at 1 or below); prints it, the label every number will carry (`results` or `orientation only, profile=<p>, governor=<g>`) and the root commands that would turn skipped items on | host | stdout (`<DATA>/preflight.json` and `.txt` when a directory is given) | 0 state read, whatever it is; 2 something that must be readable is not (no `/sys`) |
| `plan [--group G,..] [--item ID,..] [--profile full\|smoke] [--scale full\|quick] [--jobs N] [--with-validate] [--variants V,..]` | the ordered items with their run counts (from the sweep files), what each would do on this host (`run`, `not run (environment not confirmed: <need>)`, `not run (finding F-nnn)`, `not selected`), what each leaves; the totals; no times; with `--jobs N` also the lanes and, per item, the lane or `alone` and what it waits for (section 11) | manifest, sweep files, preflight | stdout | 0; 2 the manifest is invalid |
| `run [--resume DATA] [--profile full\|smoke] [--scale full\|quick] [--jobs N] [--with-validate] [--variants V,..] [--group G,..] [--item ID,..] [--label NAME] [--peer P] [--bench-dir D] [--build-dir D] [--allow-dirty] [--redo ITEM,..] [--include-skipped ITEM,..]` | the collection phase | manifest, host | `<DATA>/` (section 4) | 0 no item failed (not-run items are outcomes, listed at the end); 1 at least one item failed after its retries; 2 refused to start (invalid manifest, dirty tree without `--allow-dirty`, a resume whose directory does not match, a build that failed); 130 interrupted (the state is saved; resume) |
| `report DATA [--out DIR] [--check]` | the processing phase: runs `check` first and prints its verdict at the top of the report, then the readers and the report scripts of the `[[derive]]` entries | `<DATA>/` only | `<DATA>/report/`; with `--check` nothing: it makes the report in memory and compares byte for byte | 0 written (or identical); 1 `--check` differs; 2 not a data directory |
| `check DATA [--complete] [--group G,..]` | every item has data or an explicit outcome; no silent gap (section 5; example below) | `<DATA>/`, manifest, annotations | stdout | 0 every item is `ran`, `not run (...)` with its command, or `not selected`, and every annotation shown is current; 1 a problem (`FAILED`, `GAP`, `DATA`, `MANIFEST`, `ANNOTATION`); 2 not a data directory. `--complete` also fails on `not run` items |
| `compare A B [--out FILE] [--across-states]` | two result sets side by side: the deltas against the noise bound (what P5 and P6 re-use; S13 compares the suite with the manual baseline with it) | A, B | stdout or `FILE` | 0 every common point is inside the bound; 1 at least one is outside; 2 an input is not a result set |

Every file the suite writes carries the label of the run (`results` or `orientation only, ...`, `SMOKE: not results` for the smoke profile, `QUICK SCALE: not results` for the quick scale, `PARALLEL xN: not results` next to either when `--jobs N` is above 1).

**Result sets for `compare`.** A and B are each a suite data directory (its `report/tables/`, the output of `tools/bench/report.py`) or a committed results folder
(`results/`). Both have per sweep a `<sweep>.csv` (one row per point: variant, value, `primary_median`, `spread_range_over_median`, repeats, commit, status) and a `noise.json`. The manual
baseline is a results folder, so S13's comparison needs no raw runs (which are git-ignored): point by point, ratio of medians against the larger of the two noise bounds of the point's class (or the
larger point bound `noise.json` lists); the output names both labels, and a point that is outside the bound while the two labels differ says so (a different governor is a reason, not a finding).

## 3. The manifest

`tools/bench/suite.toml` (schema 1; the comments at its top are the format). The tables:

| Table | Holds |
| --- | --- |
| `[[item]]` | the collection items, **in run order**. `kind`: `build`, `env` (read-only captures, each a shell command and a name), `validate` (one check of `validate.py`), `sweep` and `drift` (`runs`: sweep, runner `--only` tokens, `dir`, `tag`), `probe` (a tool whose output is a file), `profile` (`job`, `takes`, optional `name`, `cpus`, `short`). Common: `id`, `group` (`env`, `baseline`, `mdp-size`, `mdp-loss`, `mdp-load`, `mdp-scale`, `mdp-recovery`, `profile`), `stages`, `needs`, `sections`, `smoke`, `skip`, `switch`, `note` |
| `[[root_step]]` | what the owner runs as root, the ledger rows, what it enables; `needs` of an item names one |
| `[[out]]` | what is not in the suite, why, the command by hand |
| `[[derive]]` | the report phase: a reader or maker, its arguments (`{D}` `<DATA>/runs`, `{P}` `<DATA>/profiles`, `{N}` `<DATA>/noise`, `{R}` `<DATA>/report`), the sweeps it reads, the section it feeds, `new` for a reader not written yet |
| `[[artifact]]` | files of `results/` that are not a sweep's table and what produces them |
| `[[probe_pair]]` | a base job and its probe, the metric, the bottleneck id: the report ranks pairs by the measured ratio |
| `[[hypothesis]]`, `[[section]]`, `[[bl]]`, `[rule.profile_selection]` | what the hypothesis tables and the report's sections read; the numbers of the baseline report whose command names no sweep; the profile rule |

**Order** (checked by the parser): `build` first; `drift-start` before the first sweep and `drift-end` last; a repeat of a sweep for the noise bound (`noise/take-b`, `noise/take-c`) after
its reference take (the sweep in `runs`, take A); every `profile` item after every sweep (the profiles of what the sweeps flagged); everything else in the order the stages found it
(S1 to S9: the raw baselines and the reference sweeps first, then size, loss, load, scale, recovery, the rows that need the owner's environment, the profiles). A sweep's items are one invocation each: the
runner skips complete runs, so an item that was interrupted and run again finishes the sweep.

**Noise bound and its place.** The bound is derived from three takes of the same points (`tools/bench/noise.py`: take A the reference, takes B and C other invocations). In the suite take A is the suite's own run of the four
reference sweeps (`msgsize_iops`, `msgsize_bulk`, `cores_iops`, `reqresp_cores`: S1's), B and C are the items `noise-take-b`, `noise-take-c`, which come right after them; the bound is then *derived in the report phase* (`noise-bound`)
and used by every "within noise" and by the drift guard. Collection reads no bound: nothing in it is decided by a number of another item. `noise.py` reads every sweep of a take directory, so
the derive restricts take A to the four sweeps with a new flag (`--sweeps`, S12): without it the loss rows' spreads would enter the bound.

**Profiles.** The 31 configurations of `tools/profile/configs.toml` plus `oneway_overload.cpus8` are a fixed list: a probe (a what-if by a configuration key or a peer flag) is a question, and no rule over data finds it. They are
items `profile-<name>`; `takes` 3 is the full job and two short takes (`--no-allocs --no-syscalls --record-seconds 2`, folders `.r2`, `.r3`), as S8 took them. `[rule.profile_selection]` adds, from the collected data, the profile of the point of each primary
sweep that has the least CPU headroom (largest busiest-thread share, as `tools/bench/scaling.py` reads it) when no fixed job already profiles it: job `auto-<sweep>-<value>`, one take, marked *auto* in the ranking. The rule is evaluated before the profile group
starts; a host that cannot read the share leaves the list alone and says so. The scratch-build probe of S8 (a source constant changed in a copy) is out of the suite: the suite measures the tree under test and changes no source.

**Not-run items.** An item whose `needs` is not read as ready by `preflight` is recorded `not run (environment not confirmed: <need>)` with its command (the `check` output prints it); a later `run --resume` re-reads the state and takes it once the owner's cycle was done.
An item with `skip = "F-nnn"` is a row a finding makes fail by itself (raw UDP through the shim, F-020; raw UDP one-way from several senders, F-040; the baselines' fan-out, F-039): never attempted, recorded `not run (finding F-nnn)`; `--include-skipped ITEM` attempts it.

## 4. Data layout and guarantees

One directory per suite run, `runs/suite-<label>-<commit12>[-dirty|-smoke|-quick][-par<N>]-<n>/` (git-ignored; `<label>` the build under test, default `unoptimized`; `<n>` the next free number):

```
suite.json                 state file: written after every item (write, then rename), schema below
manifest.toml              the manifest as the run read it (its hash is in suite.json)
preflight.json, preflight.txt
env/<capture>.txt          items env-capture
validate/<check>.txt, validate/runs/
runs/<sweep>/<run-id>/     the runner's raw runs (run.json, series.csv, the peers' files, logs, bench.json): report.py's RUNS_DIR
noise/take-b/, noise/take-c/, drift/start/, drift/end/    the same layout, one folder per invocation
profiles/<job>[.rN]/       profile.py's folders (raw/, derived/, summary.txt, profile.json, command.txt, state.json); never read as sweeps
profiles/auto.toml         the configurations of the `auto-` jobs the selection rule added (profile.py's --configs file); `suite.json` `auto_items` lists them
probes/eviction.md
items/<id>/command.txt, log.txt, attempts.json    the argv, the output of every attempt
aside/<sweep>/<run-id>/    runs set aside (flagged) and what replaced them
report/                    processing phase (section 6)
```

`suite.json`: `schema`, `manifest_hash`, `profile` (`full` or `smoke`), `scale` (`full` or `quick`; each item of a quick directory also records `shortened`), `jobs`, `jobs_requested`, `lanes`, `lane_cores` (section 11; each item of a parallel directory also records `lane` and `cpus`), `variants`, `label`, `build_label`, `runner_args` (the programs and options the directory was started with: a resume takes them from here), `build` (`commit`, `dirty`, `compiler`, `flags`, the `mdp_peer` and baseline paths, `reference` commit when the tree is the frozen baseline), `preflight` (the state read and the label), `started` and `finished`
(clock readings: recorded, never decided on), and per item `outcome` (`ran`, `failed`, `not run (environment not confirmed)`, `not run (finding)`, `not run (off by default)`, `not selected`, `interrupted`), `text`, `attempts`, `exit`, `started`, `ended`, `runs` (count), `run_folders`, `load_seen` (the load average and the busy share of the pinned CPUs at the start of the item: recorded, the runner flags a neighbour per run), `aside` (the runs set aside and why), `flagged` (runs still flagged after the retake: the report leaves them out). An item that was running when the suite was stopped by an interrupt is `interrupted` in the file, one that was running when the suite was killed (SIGKILL, a crash) is `running`: `check` calls either a problem (`GAP`) and a resume takes it again. The env captures of the host that exit non-zero (a program the host lacks) are recorded in their files and in the item's `text`; they do not fail the item.

Guarantees: **sequential** (one item at a time; with `--jobs`, section 11, items that do not depend on each other run at the same time, in lanes of their own CPUs); **resumable** (`run --resume DATA` skips `ran`, retries `failed` and re-reads the state of `not run (environment...)` items; a second `run` over a finished directory does nothing, exit 0);
**a failed item is recorded and the suite goes on**: an item that exits with failure is run once more (`retries`, the runner retakes a failed run: F-029), then recorded `failed` (exit 1 at the end); **a flagged run is set aside once and retaken**
(a run with `noisy_neighbour`, `dirty_tree` or a power-state change within the item is moved to `aside/` and the item invoked again: the procedure S4 and S7 followed by hand); **no resume into the wrong directory**: a dirty tree is refused at the start (`--allow-dirty` for development; every run is then flagged `dirty_tree` by
the runner and the report leaves it out), a resume whose recorded commit, dirty flag, manifest hash or profile differs from the present is refused (exit 2) with the difference; `--redo ITEM` moves the item's data to `aside/` and takes it again.

## 5. `check`, `preflight`, `plan`: worked examples

The host of the examples is canned state (mains power, profile `balanced`, governor `powersave`, namespaces absent; `sm.EXAMPLE_STATE` in the library), the manifest is the committed one; the blocks are generated by `tools/bench/suite_inventory.py` and
`--check` fails when they differ from what `tools/bench/lib/suite_manifest.py` prints. A real `run` writes the same texts from the state it reads.

`plan --group mdp-loss` (the counts are `points x variants x repeats` of the sweep files after the item's `--only`; the three netem sweeps and the raw UDP shim rows are not run on this host and say why):

<!-- generated:begin plan-example -->
```
suite p4-baseline  manifest 781c5daba141  profile full
label: orientation only, profile=balanced, governor=powersave

no  item                           group     count     would                                            leaves (under <DATA>)
30  reqresp_loss                   mdp-loss  runs 20   run                                              runs/<sweep>/<run>/
31  reqresp_burst_loss             mdp-loss  runs 20   run                                              runs/<sweep>/<run>/
32  reqresp_mixed_transfer_64mib   mdp-loss  runs 10   run                                              runs/<sweep>/<run>/
33  reqresp_mixed_transfer_256mib  mdp-loss  runs 10   run                                              runs/<sweep>/<run>/
34  reqresp_mixed_loss             mdp-loss  runs 15   run                                              runs/<sweep>/<run>/
35  loss_wide                      mdp-loss  runs 60   run                                              runs/<sweep>/<run>/
36  loss_wide_shim                 mdp-loss  runs 60   run                                              runs/<sweep>/<run>/
37  loss_wide_shim-raw-udp         mdp-loss  runs 120  not run (finding F-020)                          runs/<sweep>/<run>/
59  reqresp_rtt                    mdp-loss  runs 70   not run (environment not confirmed: netns-1500)  runs/<sweep>/<run>/
60  reqresp_loss_netns             mdp-loss  runs 40   not run (environment not confirmed: netns-1500)  runs/<sweep>/<run>/
61  loss_wide_netns                mdp-loss  runs 180  not run (environment not confirmed: netns-1500)  runs/<sweep>/<run>/

11 items: 7 to run (195 sweep runs), 3 not run (environment not confirmed), 1 not run (finding), 0 not run (off by default), 0 not selected
upper bound of the pass, from the manifest's `[cost]` constants and the sweep files (no clock; `python3 tools/bench/suite_cost.py bound` re-takes it): sequential 70.4 min (195 sweep runs; sweep 70.4 min)
  not in the bound: validation checks are not in the bound (off by default; they judge at their own windows); a run that does not end by itself (stuck 60 s after its window, then taken again once); an item that fails in a lane and is taken again alone; building the programs; the host being slower than the one `[cost]` was measured on
root commands that would turn the skipped items on (the suite never runs them):
  sudo tools/env/netns.sh --mtu 1500 up  [O-067]  enables 3 items
```
<!-- generated:end plan-example -->

`plan --group env,baseline --profile smoke` (the smoke profile runs the items that have a `smoke` entry, with the runner's smoke override, on the fixtures of `tests/bench/fixtures` in the gate):

<!-- generated:begin plan-smoke-example -->
```
suite p4-baseline  manifest 781c5daba141  profile smoke
label: orientation only, profile=balanced, governor=powersave

no   item                group     count        would                                      leaves (under <DATA>)
1    build               env       builds 3     run                                        build/bench-release, build/bench-release-g, build/alloc; build ids in suite.json
2    env-capture         env       captures 12  run                                        env/*.txt (12 captures)
3    validate-placement  env       -            not run (off by default: --with-validate)  validate/placement.txt, validate/runs/
4    validate-netem      env       -            not selected (smoke)                       validate/netem.txt, validate/runs/
5    validate-loss       env       -            not selected (smoke)                       validate/loss.txt, validate/runs/
6    validate-calibrate  env       -            not selected (smoke)                       validate/calibrate.txt, validate/runs/
7    validate-warmup     env       -            not selected (smoke)                       validate/warmup.txt, validate/runs/
8    validate-repro      env       -            not selected (smoke)                       validate/repro.txt, validate/runs/
9    validate-noise      env       -            not selected (smoke)                       validate/noise.txt, validate/runs/
10   drift-start         env       runs 1       run                                        drift/start/<sweep>/<run>/
11   msgsize_iops        baseline  runs 1       run                                        runs/<sweep>/<run>/
12   msgsize_bulk        baseline  runs 40      not selected (smoke)                       runs/<sweep>/<run>/
15   noise-take-b        env       runs 140     not selected (smoke)                       noise/take-b/<sweep>/<run>/
16   noise-take-c        env       runs 105     not selected (smoke)                       noise/take-c/<sweep>/<run>/
17   msgsize_bulk_large  baseline  runs 45      not selected (smoke)                       runs/<sweep>/<run>/
18   tcp_buffer_iops     baseline  runs 25      not selected (smoke)                       runs/<sweep>/<run>/
65   offload_iops        baseline  runs 30      not selected (smoke)                       runs/<sweep>/<run>/
66   reqresp_offload     baseline  runs 30      not selected (smoke)                       runs/<sweep>/<run>/
67   sockbuf_iops        baseline  runs 60      not selected (smoke)                       runs/<sweep>/<run>/
68   reqresp_sockbuf     baseline  runs 40      not selected (smoke)                       runs/<sweep>/<run>/
102  drift-end           env       runs 1       run                                        drift/end/<sweep>/<run>/

21 items: 5 to run (3 sweep runs), 0 not run (environment not confirmed), 0 not run (finding), 1 not run (off by default), 15 not selected
off by default: 1 `validate` items are recorded `not run (off by default: --with-validate)`; --with-validate takes them (an item named with --item runs whatever its group)
```
<!-- generated:end plan-smoke-example -->

`check` of a finished directory of that host in which `loss_wide` failed twice and `reqresp_burst_loss`'s folder was deleted afterwards (`check --group mdp-loss`; without the filter every item has a row; exit 1):

<!-- generated:begin check-example -->
```
check runs/suite-unoptimized-5ad1091fd181-1  manifest 781c5daba141 (matches)  profile full  label: orientation only, profile=balanced, governor=powersave

item                           outcome                                          runs
reqresp_loss                   ran                                              20
reqresp_burst_loss             ran                                              20
reqresp_mixed_transfer_64mib   ran                                              10
reqresp_mixed_transfer_256mib  ran                                              10
reqresp_mixed_loss             ran                                              15
loss_wide                      failed (exit 1, attempts 2)
loss_wide_shim                 ran                                              60
loss_wide_shim-raw-udp         not run (finding F-020)
reqresp_rtt                    not run (environment not confirmed: netns-1500)
reqresp_loss_netns             not run (environment not confirmed: netns-1500)
loss_wide_netns                not run (environment not confirmed: netns-1500)

not run, with the command that takes it:
  loss_wide_shim-raw-udp: python3 tools/bench/run.py loss_wide_shim --only variant=udp_mmsg,udp_raw --runs-dir <DATA>/runs
  reqresp_rtt: python3 tools/bench/run.py reqresp_rtt --runs-dir <DATA>/runs
  reqresp_loss_netns: python3 tools/bench/run.py reqresp_loss_netns --runs-dir <DATA>/runs
  loss_wide_netns: python3 tools/bench/run.py loss_wide_netns --runs-dir <DATA>/runs

problems:
  DATA reqresp_burst_loss: ran, but runs/reqresp_burst_loss/ is missing
  FAILED loss_wide: exit 1 after 2 attempts
11 items: 1 failed, 3 not run (environment), 1 not run (finding), 6 ran
check: FAIL, exit 1
```
<!-- generated:end check-example -->

`preflight` (read only):

<!-- generated:begin preflight-example -->
```
preflight (read only: nothing was changed)

what                         read
mains power                  yes
platform profile             balanced
governor (pinned CPUs)       powersave
turbo                        on
load average (1 min)         0.13
free disk under runs/ (GiB)  775
kernel.perf_event_paranoid   2
build                        unoptimized 5ad1091fd181 (release O3, GCC)
tree                         clean

label of every number of this run: orientation only, profile=balanced, governor=powersave

need         state
netns-1500   not confirmed
netns-9000   not confirmed
offload      not confirmed
buffers      not confirmed
second-host  not confirmed
perf         ready

root commands that turn skipped items on (given, never run by the suite):
  powerprofilesctl set performance ; sudo cpupower frequency-set -g performance   [O-060, O-100] every number being a result instead of orientation only
  sudo tools/env/netns.sh --mtu 1500 up   [O-067] round trip, loss under netem, per-peer paths
  sudo tools/env/netns.sh --mtu 9000 up ; sudo tools/env/mtu_netns.sh run   [O-067, O-061] real MTUs on a veth
  sudo tools/env/offload.sh --all off up   [O-067] offloads on and off
  sudo tools/env/sysctl.sh --buffers 33554432 up ; sudo tools/env/sysctl.sh down   [O-067] socket buffers above net.core.rmem_max
  a second host and a physical link (the owner provides them)   [O-005] the physical network row
```
<!-- generated:end preflight-example -->

## 6. The report: generated and curated

`report DATA` writes `<DATA>/report/`: `report.md` (reads in order: state and label, the check verdict, environment, noise bound, ceilings, primary workload, size classes, loss, load, scalability, recovery, profiles and ranked bottlenecks, drift and flags,
hypotheses, limitations, not-run list with commands, how each number is re-taken), a page per section (`sections/<id>.md`, the ids of `[[section]]`: they correspond one to one to the pages of S1 to S9), `tables/` (the output of `tools/bench/report.py`: per sweep a page, `.csv`, `.runs.csv`, `.compare.csv`, plots with their source json),
`derived/<id>.md` (one file per `[[derive]]` entry: the reader's output), `ranking.md`, `annotations.md`. Deterministic: the same directory gives the same bytes (`report --check`); a copy of the final one is committed to `results/` by the owner's stage (S13).

**Generated (every one with the rule written in the report):** every number and table; plots; the noise bound; every "within noise" statement (the ratio against the bound of the class, larger of the two points' bounds); crossovers (where a library curve crosses a baseline's: linear interpolation between the two points around the sign change of the difference, with the interval the two points' noise bounds allow; "no crossing in the range" otherwise); the eligibility list
(per run: eligible or the flags); the anomaly flags (`anomaly-flags`: a point bimodal when its repeats split in two clusters more than the bound apart, as F-022 and F-030; a spread above the class bound; an ineligible or failed run; runs of a build that differs from the rest of their sweep); the drift guard (median of each reference point at the end against the start, in the noise bound of its class: "the machine drifted"
or "did not drift beyond the bound"); the bottleneck ranking (each `[[probe_pair]]`'s measured ratio, the primary workload's rows first, and per job the share by function and thread from the folded stacks; items with no probe pair are listed with the profile's own evidence and an annotation); the hypothesis tables (per hypothesis the rows that test it, what each row shows against its stated test, `not tested` where its rows were not run: the `[[hypothesis]]` entries);
the not-run list with each item's command; the retake commands. A flag is a line with the row id and the evidence; whether a flag is a finding is a human step (the register).

**Curated: annotations.** The analysis the stage pages wrote in words is kept in `tools/bench/annotations/<section>.toml`, one entry per row, finding or section:

```toml
[[note]]
id = "S3-primary-1"                                   # unique
row = "reqresp_outstanding_mtu9000/unoptimized/64"    # sweep/variant/value, a row of tables/<sweep>.csv; or `finding = "F-008"`; or `section = "primary"`
metric = "primary_median"                             # the column the words were written against
written_against = 28656                               # its value then
tolerance = "6%"                                      # default: the noise bound of the row's class in the directory; a wider one carries a reason
text = "..."                                          # the words
```

The report prints a note beside the generated numbers of its row (under the sweep's table) or finding, or at the head of its section. `check` fails (`ANNOTATION`) when a note is stale: its row is gone from a sweep that ran, its number moved beyond the tolerance, its finding is no longer open or has no witness, its section does not exist. A note whose sweep did not run in the directory is not shown and not checked
(the not-run list says so); a note is written for the baseline build and is shown only for a directory whose `build.reference` is that commit (another build gets its own notes with `--annotations DIR`, or none). The report prints a stale note, marked STALE, rather than dropping it: prose cannot outlive its data and cannot disappear silently.

## 7. Variants, profiles of the run, builds

`--variants unoptimized,tcp_framed,...` filters each sweep item's runs to the variants named; an item with none left is `not selected (variants)`. The sweep files list the library as `unoptimized`, which stands for the tree under test: P5 and P6 run `./run_benchmarks.sh run --variants unoptimized --label <name> --peer <path>` (or `--build-dir`)
on their build and `compare` the two directories (the baselines' rows are not taken again; `compare` reads them from the baseline). When the tag `mdp-optimized` exists (O-071) the files list `optimized` and `--variants optimized` selects it. `--profile full` is the sweeps' own repeats, duration and warm-up (results, or orientation-only numbers by the label);
`--profile smoke` is the same code path with the runner's smoke override (`run.py --smoke`: about a second per run, one repeat, every run flagged `smoke_override` and never eligible; `profile.py --smoke` exists) over the items that have a `smoke` entry; every file it writes is labelled `SMOKE: not results`.

`--scale quick` (the owner's rulings R-29 and R-32) is the other shortening: **every item the full profile runs, in the same order**, each at its kind's short form, and a pass over all of them is **bounded by construction to the budget of the manifest** (`[quick] budget_s`, 15 min; section 13). The first lever is parallelism (R-33, section 11): `--jobs` defaults to the host's lanes at this scale, and the lanes need not fit an item. The second is the number of runs: a run costs its window plus an overhead that does not shrink with the window, so the bound is the number of runs: a sweep item takes ONE point (the middle value of the distinct values the entry selects, every variant of it) at its first repeat, at the runner's quick window (1 s of load with 0.5 s of warm-up inside it; every run flagged `quick_override`, never eligible), the profile jobs are the named subset of the manifest (`quick = { seconds = N }`, taken with `profile.py --smoke`, 1 s windows; `plan` says how many of the 32 are not taken and the others are `not selected (quick)`), the eviction probe takes its one 8-peer point, the build and the captures have no window. The validation checks are off by default (R-31) and are not in the bound. `plan --scale quick` prints the bound of the pass, sequential and with the lanes of the plan (those of the host by default), and the budget; `tests/bench/test_suite.py` fails when the bound of the default pass (the canned host and this host) or the sequential one exceeds it. The label of every number is `QUICK SCALE: not results; <the host's label>`; the directory ends `-quick-<n>`; `suite.json` records `scale`. Two decisions keep the report whole and honest: the noise bound is **not derived** from the takes of a quick directory (the report says `not derived: QUICK SCALE`; a bound from a full directory can be given with `report --noise FILE`), and the notes written against full numbers are not shown. `compare` refuses a quick set against a full one unless `--across-scales`. It is exclusive with `--profile smoke`; `run --resume` refuses a directory of another scale.

`plan --group env --scale quick`:

<!-- generated:begin plan-quick-example -->
```
suite p4-baseline  manifest 781c5daba141  profile full  scale quick
label: QUICK SCALE: not results; orientation only, profile=balanced, governor=powersave

no   item                group  count        would                                      leaves (under <DATA>)
1    build               env    builds 3     run, nothing to shorten                    build/bench-release, build/bench-release-g, build/alloc; build ids in suite.json
2    env-capture         env    captures 12  run, nothing to shorten                    env/*.txt (12 captures)
3    validate-placement  env    -            not run (off by default: --with-validate)  validate/placement.txt, validate/runs/
4    validate-netem      env    -            not run (off by default: --with-validate)  validate/netem.txt, validate/runs/
5    validate-loss       env    -            not run (off by default: --with-validate)  validate/loss.txt, validate/runs/
6    validate-calibrate  env    -            not run (off by default: --with-validate)  validate/calibrate.txt, validate/runs/
7    validate-warmup     env    -            not run (off by default: --with-validate)  validate/warmup.txt, validate/runs/
8    validate-repro      env    -            not run (off by default: --with-validate)  validate/repro.txt, validate/runs/
9    validate-noise      env    -            not run (off by default: --with-validate)  validate/noise.txt, validate/runs/
10   drift-start         env    runs 1       run, quick                                 drift/start/<sweep>/<run>/
15   noise-take-b        env    runs 16      run, quick                                 noise/take-b/<sweep>/<run>/
16   noise-take-c        env    runs 12      run, quick                                 noise/take-c/<sweep>/<run>/
102  drift-end           env    runs 1       run, quick                                 drift/end/<sweep>/<run>/

13 items: 6 to run (30 sweep runs), 0 not run (environment not confirmed), 0 not run (finding), 7 not run (off by default), 0 not selected
off by default: 7 `validate` items are recorded `not run (off by default: --with-validate)`; --with-validate takes them (an item named with --item runs whatever its group)
quick scale, not results: every sweep item the full profile runs is run, in the same order, each at ONE point (the middle value of what it selects, every variant of it) and its first repeat, with the runner's quick override (1 s of load with the warm-up inside, 0.5 s warm-up, 1 repeat); a profile job takes one take with the profile tool's short windows, and only 0 of the 0 jobs are in the quick selection (none are not taken); `would` says how each item is shortened: quick = the runner's quick override; windows = the profile tool's short windows or the probe's quick command; not shortened = no short form, run as the full profile runs it; nothing to shorten = no window (build, captures).
the noise bound is not derived from quick takes (the report says so)
upper bound of the pass, from the manifest's `[cost]` constants and the sweep files (no clock; `python3 tools/bench/suite_cost.py bound --scale quick` re-takes it): sequential 2.3 min (30 sweep runs; sweep 1.9 min, build 0.2 min, env 0.2 min, drift 0.1 min)
  not in the bound: validation checks are not in the bound (off by default; they judge at their own windows); a run that does not end by itself (stuck 60 s after its window, then taken again once); an item that fails in a lane and is taken again alone; building the programs; the host being slower than the one `[cost]` was measured on
  budget of the quick scale: 15.0 min; the bound of this plan (--jobs 1: sequential) fits it
```
<!-- generated:end plan-quick-example -->

## 8. Out of the suite

Anything that needs the owner at the keyboard (the root steps of the table above; `preflight` prints their commands), a second host (O-005), or a drive (CLAUDE.md: ask first). The [inventory](suite-inventory.md) lists each with its reason and the command by hand:
the netem read-back, the sleep-constant probe (a scratch build), kernel-side profiles and `perf lock`/`bpftrace`, the original-against-this-tree comparison of an earlier phase (the original is a variant of `cores_iops`), and what no sweep, tool or driver covers (not tested).

## 9. What the inventory and its checks hold

[suite-inventory.md](suite-inventory.md) lists every item (stage, command, needs, data left, table, report section), every derived reader, every profile job, the map of every file of `results/` to its producer, and of every BL number of the [baseline report](report.md) to its items and readers.
`tools/bench/suite_inventory.py --check` (the gate) fails when a file of `results/` has no producer, a profile folder has no item or the takes of an item differ from the folders, a configuration of `tools/profile/configs.toml` has no item, a BL number has no producer, a sweep or job that a stage page runs by command has no item, a reader and sweep a stage page names has no `[[derive]]`,
a sweep the report lists as not run is run by an item that does not need the owner's environment, a ready sweep or one of its points is taken by no item. The collection stage's coverage test is `suite_manifest.coverage_problems`.

## 10. What the later stages find changed

The stage briefs were amended where the design found them wrong or incomplete; each amendment is in the brief. In short:

- S11: the noise item is not "before the sweeps that quote it" but a repeat after their reference take (section 3); `tools/profile/` already has the profile jobs (S8), so the work is the items, the selection rule and the data directory; the runner gains `--smoke` (one repeat, 1 s, 0.5 s warm-up, the flag `smoke_override`, never eligible and in no median even in orientation mode) and `--read-back` (the dry run did not read the environment, so the design's "would be REFUSED" needed it); `profile.py` gains `--configs` for the `auto-` jobs; the suite sets aside flagged runs and retakes them once (section 4: a change of the power state is a change of the kinds of reason the runner gave, mains power, profile, governor); the drift guard and the readiness read-back are specified here; the hidden options `--tool NAME=PATH`, `--runner-arg`, `--env-dir`, `--repo`, `--out-root` and `--manifest` are the self-test's (stand-ins for the runner, the validation and the profile jobs).
- S12: `noise.py` gains `--sweeps`; the annotations' format, staleness rules and build scope are fixed (section 6); the readers marked `new` in the manifest are S12's; the report's sections are the manifest's `[[section]]` entries.
- S13: `compare` takes the committed `results/` folder as one side (the manual baseline has no raw runs in the repository), per point against the noise bound, and the BL table of the baseline report is the checklist: every BL number is a row of a `<sweep>.csv` or a reader's output the suite produces.
- S14: the guide's commands are run by a gate test over the smoke profile; the root commands are those of the `[[root_step]]` table.

## 11. `--jobs N`: independent items at the same time (R-30)

The owner's word (R-30): "can we add flag to parallellize benchmarks when --scale quick is not quick enough?". Built as `--jobs N` of `plan`, `preflight`, `run` and `all`; R-32 then made it the first lever of the quick scale (the owner: "the very first point for quick run is parallelism, while it is essentially a smoke benchmark we do not care actually about results, with quick we mostly care about benchmarks itself - all can run, output readable numbers, no bugs, no errors"), so the quick scale has a default and the lanes need not fit an item. The decisions, each from the code it relies on:

**The default.** At the quick scale (not the smoke profile, not the full scale: those stay at 1) `--jobs` defaults to `suite_schedule.default_jobs(pool)`: one lane for each `LANE_CORES` = 5 cores of the pool (the cores a lane may take: the budget of the common sweep, 4, and the runner's own), at most `MAX_DEFAULT_LANES` = 8, and 1 (no parallelism) when the pool holds fewer than 10 cores, `taskset` is missing, or the programs cannot be given to the lanes' runners (no item `build` among the selected and no `--no-build`). `all --scale quick` is therefore parallel without a flag, and `--jobs 1` is one item at a time. The canned host below (23 cores in the pool) gets 4 lanes of 5.

**Never results.** Items that run at the same time share the last-level cache, the memory bandwidth, the loopback's softirq work, the turbo and power budget and the kernel's ephemeral ports; no choice of CPUs isolates those. So `--jobs N` above 1 is **refused (exit 2) unless `--scale quick` or `--profile smoke`** is given, with that reason; with the full scale there is no parallel number. The label of every file is `QUICK SCALE: not results; PARALLEL xN: not results; <the host's label>` (`SMOKE: not results; ...` for the smoke profile), the directory name ends `-par<N>-<n>` after `-quick` or `-smoke`, `suite.json` records `jobs` (the lanes the host gave), `jobs_requested`, `lanes`, and per item `lane` and `cpus`; every run taken in a lane carries the runner's new flag `parallel_override` (`run.py --parallel N`: environment category, so never eligible, and in the tables only as an orientation number like `quick_override`: `aggregate.ORIENTATION_FLAGS`).

**Lanes: CPUs of their own, without a change of either tool.** `Runner.__init__` takes `allowed = os.sched_getaffinity(0)`, `hostenv.choose_cpus(n, allowed)` picks a run's CPUs and the runner's own CPU from it (an `unrestricted` budget is `len(allowed)`), and `profile.py` calls `choose_cpus(n)` which reads the same mask; every child is started under `taskset -c` of those CPUs (`procs.prefix`). So an item started as `taskset -c LANE <command>` is confined to its lane, and every pinning the tools make happens inside it. The lanes are dealt by `suite_schedule.host_cores` and `make_lanes` from the host's physical cores (the hardware threads of a core stay together), in the order `choose_cpus` prefers them (the performance cores of a hybrid processor first), round robin, so each lane has the same mix of core types; **the core of CPU 0 is in no lane** (interrupts land there; the suite itself runs there). An item needs `budget + 1` cores of a lane (its CPU budget and the runner's CPU, as `choose_cpus` gives it; a budget of `unrestricted` needs them all). `N` is capped to `min(N, pool // smallest need of an item that can run in a lane)` and the lanes are `pool // N` cores wide; fewer than two lanes is refused (exit 2) with the numbers. `plan` says both.

**What runs alone** (nothing else runs while it does): the kinds that look at the whole host (`build`, `env`, `validate`, `probe`, `drift`: the validation checks judge bounds on the whole host and the guard's two ends are taken on an idle one, so they run as in a sequential run) (a validation check that is off is not scheduled at all: section 12), an item that `needs` a root step (the namespaces, the offloads, the socket buffers, a second host: shared host state, never parallel), and an item that would build the original itself. Everything else (`sweep`, `profile`) runs in a lane.

**Lanes need not fit an item (R-32).** An item that needs more cores than a lane has (`reqresp_fairness_overload`: budget 8, 9 cores; `cores_iops`: `unrestricted`) used to run alone, which on a host of 5-core lanes held back every item after it. It now runs in a lane under the lane's mask, and the runner, told it runs beside others (`--parallel N`), calls `hostenv.choose_cpus(n, allowed, overcommit=True)`: when the mask has fewer CPUs than the budget every CPU of the mask is the run's set and the processes share it (note `overcommitted: the CPU budget is N and the CPUs this run may use are K, so the processes share them`; the run is flagged `cpu_overcommit`, and is never eligible). Without `--parallel` the runner refuses a mask that is too small, as before (`tests/bench/test_runner.py`, `test_parallel_overcommit`). The quick scale is not a measurement: it asks that every item runs and its record is valid.

**The profile tool is told too.** A profile job in a lane gets `--parallel N` (`profile.py`: refused without `--smoke`, as the runner refuses it without `--quick`) and calls `choose_cpus(n, overcommit=True)`; the job records the note in `summary.txt` and `profile.json`. Its limit for a stuck run is `GRACE_S` (60 s) beyond the load, as the runner's `--grace`: the peers wait 30 s for their drain, and a limit equal to that made a slow drain of 16 senders a timeout (F-056; `tests/profile/test_profile_tools.py`, `test_lane_and_limit`).

**A quick point that cannot work is named, not failed (F-057).** The middle value is a rule about ranges, not about windows. Three entries have a `quick_only` in the manifest: `reqresp_outage` at 0.5 s (the middle, 2 s, outlasts the 1 s window: no request completes and the record has a rate of 0), `peers_iops-udp_mmsg` at one sender and `topology_iops-baselines` at 1:1 (raw UDP from several unpaced senders waits for a dropped end marker: F-040; it fails at its limit, twice, alone). `tests/bench/test_suite.py` (`test_quick_points_and_lanes`) holds the points and that every other entry is its middle value. A record whose load made no progress is a measured rate of 0 and is in the tables (F-058, `tests/bench/test_report.py`, `test_zero_rate`); the original, which prints one rate line a second, is killed after the lines it keeps (3 s at the quick window, F-054, `tests/bench/test_runner.py`, `test_original_window`).

**An item that fails in a lane is taken again alone.** A failure that comes from sharing CPUs must not fail the pass. Each item that failed in a lane (after the item's own two attempts) is, once the lanes are empty and in manifest order, set aside as `--redo` does and taken again alone. If it runs it is `ran`, its record says `retaken_alone` (the lane) and `first_failure` (why), its first data is under `aside/`, and the end of the pass lists it; if it fails again it is a failure (`check` fails, exit 1). The time of a retake is not in the bound (`plan` says so); `tests/bench/test_suite.py` (`test_parallel_run`) holds both outcomes with a stand-in runner that fails only when started with `--parallel`.

**Order only where it matters.** An item that runs alone waits for every item before it and holds back every item after it; an item in a lane waits for the last alone item before it, for an earlier item of the same sweep (the same runs folder, and a noise take after its reference take), and a profile job for every earlier sweep (the selection rule reads their data: it is made, as in a sequential run, when every item before the first profile job has ended, and the `auto-` jobs it adds are scheduled like the others). So `build` and `env-capture` come first, `drift-start` before every sweep, `drift-end` after everything, and a manifest order that does not matter is not kept. A failed item does not stop the others (as in a sequential run); the exit status and `check` are unchanged.

**The runners of the lanes build nothing.** Two runners that find a missing program would build into one directory at the same time, so a lane's runner is given `--no-build`, and `--jobs` above 1 is refused (exit 2) unless the item `build` is part of the run (or already `ran` in the directory) or `--no-build` is given with the programs. An item that runs the original and has no `--original-peer` runs alone, building as a sequential run does.

**The neighbour flag.** `noisy_neighbour` is the busy share of the run's own CPUs in the half second before the start (`hostenv.busy_share(pre["cpus"])`, limit 20 %), and the suite sets a flagged run aside and takes it again once. Other lanes' work is not on the lane's CPUs, so the flag fires only when something else keeps the lane's CPUs busy, and a retake would meet the same neighbours and double the item. So **in a lane a neighbour is not a reason to set a run aside**: the flag stays in the run, the item lists the run among those still flagged and the report leaves it out, as for any flagged run. Every other reason (a dirty tree, an environment that changed, the power state) still sets a run aside, and an item that runs alone, and every item of a sequential run, keeps the rule whole. The eligibility rules of the full scale are not touched: no full run can be parallel.

**One writer, readable output.** The items are taken by threads of the one suite process, so `suite.json` has one writer: every change of the document and its writing (to a temporary file, flushed, renamed) happen under one lock (`suite_data.Data.lock`), and the file is whole after every item as before. The suite's own lines keep the format `[k/n] <item> <start (...)|outcome>` (one write each, never split; the start line adds `lane B, CPUs ...` or `alone`); the commands' output goes to each item's own `items/<id>/log.txt`. An interrupt (SIGINT, SIGTERM) stops every item's command (the runners kill their children and exit 130), the items that were running are recorded `interrupted` in the state, exit 130, and `run --resume DATA` takes them again. Ctrl-C reaches the commands of the items as well as the suite (the whole foreground group gets it) and ends them by the signal, which the suite reads as the exit status -2 (or 130, the runner's own): either is an interrupt wherever it is seen, never a failure and never a reason to run the item once more, and no command is started once the stop is set (`run_command`; the regression test is `test_interrupt_command`: alone, to the whole group, in lanes).

**Resume.** A resume takes the directory's `jobs`: `--jobs M` different from the number the directory was started with is refused (exit 2) as a different scale is, because the label and the flag of every run name `N`; one that names no `--jobs` takes the directory's lanes. A directory is therefore either all sequential or all in parallel.

**Report, check, compare.** `report` is unchanged but for a `jobs` row in the state section and the page head; no note is shown (as for the quick scale); the noise bound is not derived (a quick directory). `check` names `jobs N` in its head. `compare` treats a set taken in parallel as a set of its own kind: against a set taken another way (a sequential quick set, a full one, the committed `results/`) it is refused unless `--across-scales`, which marks the comparison; two parallel sets are compared as any.

`plan --scale quick --jobs 4` on the canned host of this page (24 cores: eight performance cores of two threads, CPUs 0 to 15, and sixteen efficiency cores, CPUs 16 to 31; the core of CPU 0 is left out, so the pool is 23 cores), over seventeen items that show each kind of waiting. Computed by hand, the answers are:

* the default is `min(8, 23 // 5) = 4` lanes, each `23 // 4 = 5` cores wide, 20 of the 23 cores in lanes; lane A is the cores of index 0, 4, 8, 12, 16 of the pool (CPUs 2,3, 10,11, 17, 21, 25), lane B those of index 1, 5, 9, ... and so on;
* the sweeps with a budget of 4 need 5 cores and fit a lane; `reqresp_fairness_overload` (budget 8, 9 cores) and `cores_iops` (`unrestricted`) do not and run in a lane anyway, sharing its CPUs (`shared` in the table); `build`, `validate-loss`, `drift-start`, `eviction-probe` and `drift-end` run alone: 5 alone, 10 in a lane (`reqresp_rtt` needs the namespaces and `loss_wide_shim-raw-udp` is skipped by a finding: neither is scheduled);
* `msgsize_iops`, `msgsize_bulk`, `cores_iops`, `loss_wide`, `loss_wide_shim` and `reqresp_fairness_overload` wait for `drift-start` only and can run together; `noise-take-b` waits for the three items of its reference sweeps before it (`msgsize_iops`, `msgsize_bulk`, `cores_iops`); the three profile jobs wait for `eviction-probe` and for every sweep before them;
* the stretch from `msgsize_iops` to `reqresp_fairness_overload` has 7 items and a chain of waits of 2 (`noise-take-b` after its reference sweeps), so at least `max(2, ceil(7 / 4)) = 2` rounds of up to 4 items; the stretch of the three profile jobs, one round.

<!-- generated:begin plan-jobs-example -->
```
suite p4-baseline  manifest 781c5daba141  profile full  scale quick  jobs 4
label: QUICK SCALE: not results; PARALLEL x4: not results; orientation only, profile=balanced, governor=powersave

no   item                       group      count     would                                            lane                           after                                                leaves (under <DATA>)
1    build                      env        builds 3  run, nothing to shorten                          alone: builds with every core  every item before it                                 build/bench-release, build/bench-release-g, build/alloc; build ids in suite.json
5    validate-loss              env        -         run, not shortened                               alone: judges the whole host   every item before it                                 validate/loss.txt, validate/runs/
10   drift-start                env        runs 1    run, quick                                       alone: guard end: idle host    every item before it                                 drift/start/<sweep>/<run>/
11   msgsize_iops               baseline   runs 6    run, quick                                       lane (5 cores)                 drift-start                                          runs/<sweep>/<run>/
12   msgsize_bulk               baseline   runs 4    run, quick                                       lane (5 cores)                 drift-start                                          runs/<sweep>/<run>/
13   cores_iops                 mdp-scale  runs 4    run, quick                                       lane (every core, shared)      drift-start                                          runs/<sweep>/<run>/
15   noise-take-b               env        runs 16   run, quick                                       lane (5 cores)                 drift-start, msgsize_iops, msgsize_bulk, cores_iops  noise/take-b/<sweep>/<run>/
35   loss_wide                  mdp-loss   runs 1    run, quick                                       lane (5 cores)                 drift-start                                          runs/<sweep>/<run>/
36   loss_wide_shim             mdp-loss   runs 1    run, quick                                       lane (5 cores)                 drift-start                                          runs/<sweep>/<run>/
37   loss_wide_shim-raw-udp     mdp-loss   runs 2    not run (finding F-020)                          -                              -                                                    runs/<sweep>/<run>/
40   reqresp_fairness_overload  mdp-load   runs 2    run, quick                                       lane (9 cores, shared)         drift-start                                          runs/<sweep>/<run>/
51   eviction-probe             mdp-scale  -         run, windows                                     alone: pins its own CPUs       every item before it                                 probes/eviction.md
59   reqresp_rtt                mdp-loss   runs 2    not run (environment not confirmed: netns-1500)  -                              -                                                    runs/<sweep>/<run>/
70   profile-reqresp_open1      profile    takes 1   run, windows                                     lane (5 cores)                 eviction-probe, every sweep before it                profiles/reqresp_open1/ (raw/, summary.txt, profile.json, .r2 .r3)
76   profile-reqresp_cores1     profile    takes 1   run, windows                                     lane (2 cores)                 eviction-probe, every sweep before it                profiles/reqresp_cores1/ (raw/, summary.txt, profile.json, .r2 .r3)
77   profile-reqresp_cores4     profile    takes 1   run, windows                                     lane (5 cores)                 eviction-probe, every sweep before it                profiles/reqresp_cores4/ (raw/, summary.txt, profile.json, .r2 .r3)
102  drift-end                  env        runs 1    run, quick                                       alone: guard end: idle host    every item before it                                 drift/end/<sweep>/<run>/

17 items: 15 to run (36 sweep runs), 1 not run (environment not confirmed), 1 not run (finding), 0 not run (off by default), 0 not selected
quick scale, not results: every sweep item the full profile runs is run, in the same order, each at ONE point (the middle value of what it selects, every variant of it) and its first repeat, with the runner's quick override (1 s of load with the warm-up inside, 0.5 s warm-up, 1 repeat); a profile job takes one take with the profile tool's short windows, and only 2 of the 3 jobs are in the quick selection (none are not taken); `would` says how each item is shortened: quick = the runner's quick override; windows = the profile tool's short windows or the probe's quick command; not shortened = no short form, run as the full profile runs it; nothing to shorten = no window (build, captures).
the noise bound is not derived from quick takes (the report says so)
upper bound of the pass, from the manifest's `[cost]` constants and the sweep files (no clock; `python3 tools/bench/suite_cost.py bound --scale quick` re-takes it): sequential 8.5 min (36 sweep runs; profile 4.9 min, sweep 3.0 min, probe 0.3 min, build 0.2 min, drift 0.1 min)
  with --jobs 4: 6.7 min
  not in the bound: validation checks are not in the bound (off by default; they judge at their own windows); a run that does not end by itself (stuck 60 s after its window, then taken again once); an item that fails in a lane and is taken again alone; building the programs; the host being slower than the one `[cost]` was measured on
  budget of the quick scale: 15.0 min; the bound of this plan (--jobs 4) fits it
jobs 4: 4 lanes of 5 cores each (20 of the 23 cores a lane may take; the core of CPUs 0,1 is left out: interrupts and the suite itself)
  lane A  CPUs 2,3,10,11,17,21,25
  lane B  CPUs 4,5,12,13,18,22,26
  lane C  CPUs 6,7,14,15,19,23,27
  lane D  CPUs 8,9,16,20,24,28
2 items need more than the 5 cores of a lane and run in a lane anyway, their processes sharing its CPUs (cores_iops, reqresp_fairness_overload; the runs are flagged cpu_overcommit: the quick scale is not a measurement)
5 items run alone (each waits for every item before it and holds back every item after it), 10 in a lane
  stretch msgsize_iops .. reqresp_fairness_overload: 7 items, longest chain of waits 2, at least 2 rounds of up to 4
  stretch profile-reqresp_open1 .. profile-reqresp_cores4: 3 items, longest chain of waits 1, at least 1 round of up to 4
parallel numbers are never results: items that run at the same time share the caches, the loopback, the memory bandwidth and the power budget (every run of a lane is flagged parallel_override; a neighbour flag does not set a run aside in a lane)
root commands that would turn the skipped items on (the suite never runs them):
  sudo tools/env/netns.sh --mtu 1500 up  [O-067]  enables 1 item
```
<!-- generated:end plan-jobs-example -->

Defaults taken (ledger O-123, and O-125 for R-32): the validation checks, the probe and the drift guard run alone; a neighbour flag does not set a run aside in a lane; a resume must keep the directory's `jobs`; `--jobs` is refused when the programs are not built before. What no test of the gate can prove, and a real run shows: how many seconds `--jobs N` saves (the guide gives the one measured, with its command).

## 12. The validation checks are off by default (R-31)

The owner's word (R-31): "disable validata-* items by default in `all`; you have run them already and verified they work, right?". The seven `validate-*` items (group `env`, kind `validate`: `placement`, `netem`, `loss`, `calibrate`, `warmup`, `repro`, `noise`) are not taken unless asked for. The decisions, each from the code it relies on:

**The manifest carries it.** Each of the seven items has `switch = "validate"` in [tools/bench/suite.toml](../../../tools/bench/suite.toml); `suite_manifest.SWITCHES` maps a switch to its flag (`--with-validate`, of `plan`, `preflight`, `run` and `all`) and the manifest check refuses a switch it does not know. `suite_manifest.item_status` is the one place that decides: an item whose switch is not on, and that was not named, is `not run (off by default: --with-validate)`. The manifest hash changes with the keys, so a data directory taken with the older manifest is refused for `run --resume` (`manifest A, now B`, exit 2) and `check` says `MANIFEST ... DIFFERS` for it: take a new directory.

**The outcome is explicit and accepted.** It is recorded in `suite.json` like `not run (environment not confirmed)`, listed by `plan`, `run` and `check` (a line under the table names the items and the way to take them: `run --resume DATA --with-validate`), counted in the totals (`N not run (off by default)`), and in `suite_manifest.ACCEPTED`: `check` does not fail on it and the report does not fail either. The report says it where a reader looks: the state section has the row `validation of the harness` (`not taken` with the count and what was not judged, or `taken`), the count line `Items:` has the outcome, the section `env` replaces the listing of the checks' first lines by `Not run: ...`, and the check of the data directory is printed in the state section as always. `check --complete` (every item ran) still lists them as `INCOMPLETE`: a complete directory is one that was validated.

**What in the report reads a validation output** (found, not assumed): only the section `env` of the report (`suite_report_build.sec_env`) lists `validate/*.txt`. The noise bound is derived from the takes `noise-take-b` and `noise-take-c` and this directory's runs of the four reference sweeps (`make_noise`), never from `validate-noise` or `validate-repro`; no annotation of `tools/bench/annotations/` is keyed on a validation file; no `[[derive]]`, `[[hypothesis]]` or `[[bl]]` names a validation item (`grep -n validate tools/bench/annotations/*.toml` is empty; the only producer lists that name them are the `env.md` artifact of the committed `results/`). The manifest's `sections` of `validate-repro` and `validate-noise` said `noise` and were corrected to `env` (the key lists the sections that read the item). Nothing the full report needs is dropped; what it prints when the checks are off is the `Not run` statement and the row above.

**Explicit selection wins.** `--item validate-loss` (and `--redo validate-loss`) takes that check whatever the flag: the owner named it. `--group env` does not name its items: with the flag off the seven stay `not run (off by default)`. `--with-validate` takes all seven in any selection (`--item` or not). The smoke profile's one validation item, `validate-placement`, is off like the others (the smoke profile runs eight items without the flag, nine with it).

**With `--jobs` the alone items drop out.** Items that are off are not scheduled (`suite_schedule.make` is given the items that would run), so the seven alone items and their barriers are not in the schedule.

**Resume.** `suite.json` records `switches`; a resume keeps them and `--with-validate` on a resume adds the group (the seven become `ran` when taken; the directory's other outcomes stay); it never turns a group off.

`plan --group env` on the canned host of this page (profile `balanced`; the group has thirteen items: the build, the captures, the seven checks, the drift guard's two ends and the two noise takes). Computed by hand: six items run (`build`, `env-capture`, `drift-start`, `noise-take-b`, `noise-take-c`, `drift-end`), 6 + 140 + 105 + 6 = 257 sweep runs, seven items off:

<!-- generated:begin plan-validate-example -->
```
suite p4-baseline  manifest 781c5daba141  profile full
label: orientation only, profile=balanced, governor=powersave

no   item                group  count        would                                      leaves (under <DATA>)
1    build               env    builds 3     run                                        build/bench-release, build/bench-release-g, build/alloc; build ids in suite.json
2    env-capture         env    captures 12  run                                        env/*.txt (12 captures)
3    validate-placement  env    -            not run (off by default: --with-validate)  validate/placement.txt, validate/runs/
4    validate-netem      env    -            not run (off by default: --with-validate)  validate/netem.txt, validate/runs/
5    validate-loss       env    -            not run (off by default: --with-validate)  validate/loss.txt, validate/runs/
6    validate-calibrate  env    -            not run (off by default: --with-validate)  validate/calibrate.txt, validate/runs/
7    validate-warmup     env    -            not run (off by default: --with-validate)  validate/warmup.txt, validate/runs/
8    validate-repro      env    -            not run (off by default: --with-validate)  validate/repro.txt, validate/runs/
9    validate-noise      env    -            not run (off by default: --with-validate)  validate/noise.txt, validate/runs/
10   drift-start         env    runs 6       run                                        drift/start/<sweep>/<run>/
15   noise-take-b        env    runs 140     run                                        noise/take-b/<sweep>/<run>/
16   noise-take-c        env    runs 105     run                                        noise/take-c/<sweep>/<run>/
102  drift-end           env    runs 6       run                                        drift/end/<sweep>/<run>/

13 items: 6 to run (257 sweep runs), 0 not run (environment not confirmed), 0 not run (finding), 7 not run (off by default), 0 not selected
off by default: 7 `validate` items are recorded `not run (off by default: --with-validate)`; --with-validate takes them (an item named with --item runs whatever its group)
upper bound of the pass, from the manifest's `[cost]` constants and the sweep files (no clock; `python3 tools/bench/suite_cost.py bound` re-takes it): sequential 61.9 min (257 sweep runs; sweep 58.9 min, drift 2.6 min, build 0.2 min, env 0.2 min)
  not in the bound: validation checks are not in the bound (off by default; they judge at their own windows); a run that does not end by itself (stuck 60 s after its window, then taken again once); an item that fails in a lane and is taken again alone; building the programs; the host being slower than the one `[cost]` was measured on
```
<!-- generated:end plan-validate-example -->

The same with `--with-validate` (the seven take their `run` rows; the counts of sweep runs are the same):

<!-- generated:begin plan-validate-on-example -->
```
suite p4-baseline  manifest 781c5daba141  profile full
label: orientation only, profile=balanced, governor=powersave

no   item                group  count        would  leaves (under <DATA>)
1    build               env    builds 3     run    build/bench-release, build/bench-release-g, build/alloc; build ids in suite.json
2    env-capture         env    captures 12  run    env/*.txt (12 captures)
3    validate-placement  env    -            run    validate/placement.txt, validate/runs/
4    validate-netem      env    -            run    validate/netem.txt, validate/runs/
5    validate-loss       env    -            run    validate/loss.txt, validate/runs/
6    validate-calibrate  env    -            run    validate/calibrate.txt, validate/runs/
7    validate-warmup     env    -            run    validate/warmup.txt, validate/runs/
8    validate-repro      env    -            run    validate/repro.txt, validate/runs/
9    validate-noise      env    -            run    validate/noise.txt, validate/runs/
10   drift-start         env    runs 6       run    drift/start/<sweep>/<run>/
15   noise-take-b        env    runs 140     run    noise/take-b/<sweep>/<run>/
16   noise-take-c        env    runs 105     run    noise/take-c/<sweep>/<run>/
102  drift-end           env    runs 6       run    drift/end/<sweep>/<run>/

13 items: 13 to run (257 sweep runs), 0 not run (environment not confirmed), 0 not run (finding), 0 not run (off by default), 0 not selected
upper bound of the pass, from the manifest's `[cost]` constants and the sweep files (no clock; `python3 tools/bench/suite_cost.py bound` re-takes it): sequential 61.9 min (257 sweep runs; sweep 58.9 min, drift 2.6 min, build 0.2 min, env 0.2 min)
  not in the bound: validation checks are not in the bound (off by default; they judge at their own windows); a run that does not end by itself (stuck 60 s after its window, then taken again once); an item that fails in a lane and is taken again alone; building the programs; the host being slower than the one `[cost]` was measured on
```
<!-- generated:end plan-validate-on-example -->

`plan --group env --scale quick --jobs 4` (the lanes of section 11): with the checks off, four items run alone (`build`, `env-capture`, `drift-start`, `drift-end`) and the two noise takes are in lanes, one after the other (take C waits for B: the same sweeps); with `--with-validate` the seven checks join the alone items, so eleven run alone and the lanes are as before (`tests/bench/test_suite.py`, `test_validate_switch`, pins both counts).

<!-- generated:begin plan-validate-jobs-example -->
```
suite p4-baseline  manifest 781c5daba141  profile full  scale quick  jobs 4
label: QUICK SCALE: not results; PARALLEL x4: not results; orientation only, profile=balanced, governor=powersave

no   item                group  count        would                                      lane                           after                      leaves (under <DATA>)
1    build               env    builds 3     run, nothing to shorten                    alone: builds with every core  every item before it       build/bench-release, build/bench-release-g, build/alloc; build ids in suite.json
2    env-capture         env    captures 12  run, nothing to shorten                    alone: reads the whole host    every item before it       env/*.txt (12 captures)
3    validate-placement  env    -            not run (off by default: --with-validate)  -                              -                          validate/placement.txt, validate/runs/
4    validate-netem      env    -            not run (off by default: --with-validate)  -                              -                          validate/netem.txt, validate/runs/
5    validate-loss       env    -            not run (off by default: --with-validate)  -                              -                          validate/loss.txt, validate/runs/
6    validate-calibrate  env    -            not run (off by default: --with-validate)  -                              -                          validate/calibrate.txt, validate/runs/
7    validate-warmup     env    -            not run (off by default: --with-validate)  -                              -                          validate/warmup.txt, validate/runs/
8    validate-repro      env    -            not run (off by default: --with-validate)  -                              -                          validate/repro.txt, validate/runs/
9    validate-noise      env    -            not run (off by default: --with-validate)  -                              -                          validate/noise.txt, validate/runs/
10   drift-start         env    runs 1       run, quick                                 alone: guard end: idle host    every item before it       drift/start/<sweep>/<run>/
15   noise-take-b        env    runs 16      run, quick                                 lane (5 cores)                 drift-start                noise/take-b/<sweep>/<run>/
16   noise-take-c        env    runs 12      run, quick                                 lane (5 cores)                 drift-start, noise-take-b  noise/take-c/<sweep>/<run>/
102  drift-end           env    runs 1       run, quick                                 alone: guard end: idle host    every item before it       drift/end/<sweep>/<run>/

13 items: 6 to run (30 sweep runs), 0 not run (environment not confirmed), 0 not run (finding), 7 not run (off by default), 0 not selected
off by default: 7 `validate` items are recorded `not run (off by default: --with-validate)`; --with-validate takes them (an item named with --item runs whatever its group)
quick scale, not results: every sweep item the full profile runs is run, in the same order, each at ONE point (the middle value of what it selects, every variant of it) and its first repeat, with the runner's quick override (1 s of load with the warm-up inside, 0.5 s warm-up, 1 repeat); a profile job takes one take with the profile tool's short windows, and only 0 of the 0 jobs are in the quick selection (none are not taken); `would` says how each item is shortened: quick = the runner's quick override; windows = the profile tool's short windows or the probe's quick command; not shortened = no short form, run as the full profile runs it; nothing to shorten = no window (build, captures).
the noise bound is not derived from quick takes (the report says so)
upper bound of the pass, from the manifest's `[cost]` constants and the sweep files (no clock; `python3 tools/bench/suite_cost.py bound --scale quick` re-takes it): sequential 2.3 min (30 sweep runs; sweep 1.9 min, build 0.2 min, env 0.2 min, drift 0.1 min)
  with --jobs 4: 2.3 min
  not in the bound: validation checks are not in the bound (off by default; they judge at their own windows); a run that does not end by itself (stuck 60 s after its window, then taken again once); an item that fails in a lane and is taken again alone; building the programs; the host being slower than the one `[cost]` was measured on
  budget of the quick scale: 15.0 min; the bound of this plan (--jobs 4) fits it
jobs 4: 4 lanes of 5 cores each (20 of the 23 cores a lane may take; the core of CPUs 0,1 is left out: interrupts and the suite itself)
  lane A  CPUs 2,3,10,11,17,21,25
  lane B  CPUs 4,5,12,13,18,22,26
  lane C  CPUs 6,7,14,15,19,23,27
  lane D  CPUs 8,9,16,20,24,28
4 items run alone (each waits for every item before it and holds back every item after it), 2 in a lane
  stretch noise-take-b .. noise-take-c: 2 items, longest chain of waits 2, at least 2 rounds of up to 4
parallel numbers are never results: items that run at the same time share the caches, the loopback, the memory bandwidth and the power budget (every run of a lane is flagged parallel_override; a neighbour flag does not set a run aside in a lane)
```
<!-- generated:end plan-validate-jobs-example -->

Defaults taken (ledger O-124): off by default, `--with-validate` as the name, an item that is named runs, a resume can turn the group on, the report says plainly that the environment was not judged. What no test of the gate can prove, and a real run shows: that the checks pass on the owner's host (they read the clock; the evidence of the runs that were taken is in the P4 suite follow-up paragraph of [STATUS.md](../../STATUS.md)).

## 13. The cost of a pass: where the time goes and the bound (R-32)

The owner's ruling R-32: a quick pass must take 10 to 15 minutes; the first form of the scale (3 s windows, 3 repeats a point, every point of every sweep) took more than an hour on a host that was idle most of that time. Nothing in the pass was waiting for load: a run is its window plus an **overhead that does not depend on the window**, so shortening windows does not shorten a pass, and only fewer runs do.

**Where the overhead goes** (`tools/bench/lib/runner.py`): before the window, the reading of the neighbours (`--noise-seconds`, 0.5 s) and the start of the processes; after it, their drain and exit, the collectors' last read, the fingerprint, the building and checking of the run record, and the environment's checks. The measured overhead beyond the window, from the run folders of two suite directories taken on this host (battery, low-power profile; the numbers are orientation, the constants are upper bounds): a run of two processes about 1.8 s at the median and 1.95 s at the 90th percentile, a run of one process 2.7 s, nine processes 2.5 s, a run that took a closed-loop run first 1.9 s more. Re-take: `python3 tools/bench/suite_cost.py measure DIR...` (`--check` fails when a constant of `[cost]` is below the 90th percentile of the runs); a profile job's quick take: `python3 tools/bench/suite_cost.py profile JOB` (`--check` against the manifest's `quick` seconds).
Two kinds of run are longer than their window and the plan knows it: a run with the UDP shim lasts the shim's `plan.SHIM_TAIL_S` (30 s) beyond the window because the run waits for it, and a request/response run that restarts a peer waits out what was in flight (`restart_tail_s`, measured with the peer down 2 s).

**The bound** (`tools/bench/lib/suite_budget.py`, no clock): the sum over the runs of an item of the window and the overhead of a run of that many processes (`run_overhead_s + (processes - 2) x process_overhead_s`), the calibrations once per point and variant, the shim and restart tails, plus the constants of the build, the capture, the probe and the profile jobs. With `--jobs N` the items between two alone items are bounded by the list-scheduling bound `W/N + (1 - 1/N) x CP`. `plan` prints it for the pass it plans, under its table, and `suite_cost.py bound [--scale quick] [--jobs N] [--ready all]` prints it per item.

**The numbers** (the commands re-take them): the quick pass, `python3 tools/bench/suite_cost.py bound --scale quick` (the same as `./run_benchmarks.sh plan --scale quick`): sequential bound 14.2 min of 103 sweep runs and 8 profile jobs, 7.2 min with the 4 lanes of this host (`--jobs 4`, the default), against the budget of 15 min. The full pass, `python3 tools/bench/suite_cost.py bound`: sequential bound 12.4 h for the items that need nothing of the owner's (2272 sweep runs, 101 min of profile jobs); 15.7 h with every item counted as run (`--ready all`: 3182 sweep runs). So the answer to "5 weeks?" is about half a day to two thirds of a day for the full pass, one item after the other, on an idle host.
**Calibration of the bound against the clock** (orientation only: the host was on battery with the low-power profile, so these are neither results nor timings to quote; the whole quick pass was not run for that reason). A subset of 17 items taken for real with `./run_benchmarks.sh run --scale quick --no-build --peer ... --bench-dir ... --item <list>` (the scenario items, `msgsize_iops` and two profile jobs: 24 sweep runs and 2 profile takes): sequential, bound 4.8 min against 3.2 min of wall time (the bound is 1.5 times the wall time), every item `ran`; the same list with `cores_iops` and `reqresp_fairness_overload` added (both wider than a lane), default lanes (4): bound 2.1 min against 1.2 min of wall time (1.8 times), 18 of 18 items `ran`, no item taken again, 10 runs flagged `cpu_overcommit`, `check` ok.
