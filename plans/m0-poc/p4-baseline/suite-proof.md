# The benchmark suite: proof (P4-S13)

What the stage proved without the long run, what it did not, and the owner's procedure for the full run. The owner runs the full suite by hand ("finish S13 and S14, then I will run the
suite"), so this stage takes no full run: the brief's one unattended run, its comparison with `results/` and the committed report are the owner's step (section 4). Every command below is run
from the repository root.

## 1. State of the host when the stage ran

Read by `./run_benchmarks.sh preflight` (read only; nothing was changed), on the tree of commit `c597bd5` (clean):

```
mains power                  yes
platform profile             performance
governor (pinned CPUs)       powersave
turbo                        on
load average (1 min)         0.74
free disk under runs/ (GiB)  773
kernel.perf_event_paranoid   2
build                        unoptimized c597bd5fe03f (release O3, gcc 16.2.1)
tree                         clean

label of every number of this run: orientation only, profile=performance, governor=powersave
```

`perf` is ready; the five needs that are the owner's environment (`netns-1500`, `netns-9000`, `offload`, `buffers`, `second-host`) are `not confirmed` (the namespaces are absent, `net.core.rmem_max` is 4194304).
This is the state of S1 to S4 (performance profile, governor `powersave`), not that of S5 to S9 (`balanced`, `powersave`), and not `results` (that needs the governor `performance` too). The stopped earlier
attempt (section 3) was taken with the profile `balanced`. Smoke numbers are `SMOKE: not results` whatever the state.

## 2. Proved by a smoke run (`--profile smoke`; never results, never compared with the manual baseline)

Smoke takes the nine items that have a `smoke` entry (eight without `--with-validate`: the validation check among them is off by default) with the runner's `--smoke` override (one repeat of about a second, every run flagged `smoke_override` and never eligible): its numbers
mean nothing and `compare` has no median to compare in them (`3 with no median on a side`). It proves the machinery, not a measurement.

| Claim | Evidence (re-take) |
| --- | --- |
| Nothing to start: `plan`, `run`, `check`, `report` end to end in one command | `./run_benchmarks.sh all --profile smoke --with-validate`: preflight, 9 items `ran` (8 and `validate-placement` `not run (off by default: --with-validate)` without the flag), `check: ok, exit 0`, `report: wrote 65 files`, `check of the data directory: ok`; data directory `runs/suite-unoptimized-c597bd5fe03f-smoke-1/` (git-ignored) |
| `report` twice gives the same bytes; `report --check` accepts | `./run_benchmarks.sh report DATA --check` exit 0; the sha256 of the 65 files of `DATA/report` are identical after a second `report DATA` (scratch comparison) |
| `report --check` finds a report that a change of the tooling made stale | after the fix of F-050 it exits 1 on the report written before (`report.md: differs`), 0 after `report DATA` |
| A second `run` on a finished directory does nothing | `./run_benchmarks.sh run --resume DATA --profile smoke`: exit 0, every item `ran before`; no file under `runs/`, `env/`, `validate/`, `drift/`, `items/` changes; only the host-state records are refreshed (`preflight.json`, `preflight.txt`, `suite.json` fields `finished`, `preflight_last`: read again, never decided on) |
| A killed run is resumed and takes only the missing items | `./run_benchmarks.sh run --profile smoke` stopped by `kill -TERM` while item 19 (`reqresp_outstanding_mtu9000`) ran: the run ended with `interrupted: the state is saved`, `check` names it `running` and the three later items `pending` as `GAP`; `run --resume DATA --profile smoke` printed `ran before` for items 1, 2, 3, 10, 11, took 19, 30, 70 and 102 and nothing else; the folders of the finished items are byte for byte unchanged (`sha256sum -c` over the files of `env`, `validate`, `drift`, `runs/msgsize_iops`); `check` then `ok`; directory `runs/suite-unoptimized-c597bd5fe03f-smoke-2/` |
| A `run` after the owner's cycle takes only the skipped items; a failed item is run twice and recorded; a flagged run is set aside and retaken once; the refusals | `python3 tests/bench/test_suite.py` (`test_not_run`, `test_failure`, `test_flagged`, `test_refusals`, `test_kill_resume`, `test_interrupt`; a gate step, 114 checks) |
| `compare` works | `./run_benchmarks.sh compare runs/suite-unoptimized-c597bd5fe03f-smoke-1 runs/suite-unoptimized-c597bd5fe03f-smoke-1` (against itself) and `... smoke-1 ... smoke-2`: exit 0, `3 common points`, no median on either side (smoke); against `results`: `385 only in B`. With numbers: `./run_benchmarks.sh compare results results` (the committed baseline against itself) gives `388 common points: 347 compared, 347 inside the bound, 0 outside; 41 with no median on a side`, exit 0 |
| The owner's way of keeping a run in `results/` works | a smoke run copied to `results/suite/<name>/` (`suite.json`, `preflight.txt`, `report/`): `tools/bench/suite_inventory.py --check`, `tools/check_links.py` and `tools/release_voice.sh` accept it and `compare DATA results/suite/<name>` reads it (the copy was removed; found and fixed on the way: F-049, F-050) |
| Annotations follow `--reference` | `./run_benchmarks.sh all --profile smoke --reference 5ad1091fd181949ea313d01b187d5c60195a03c4` (`runs/suite-unoptimized-ae26dcfaacdd-smoke-1/`, the commit after the two fixes): the notes are shown (230 shown, 70 not shown for a sweep that did not run) and the 19 whose rows smoke has not got are `STALE` (`ANNOTATION ... is gone`), `check DATA` exit 1; without `--reference` no note is shown and none is checked |

Two defects of the tooling were found by this and fixed (finding first, witness, regression test; [register](../findings/README.md), [regressions](../findings/regressions.md)): F-049 (a suite run kept in
`results/suite/` failed the inventory check of the gate) and F-050 (the links of `report.md` pointed outside the report).

## 3. The earlier attempt, as evidence of the first twelve items

The owner stopped a full run: `runs/suite-unoptimized-c597bd5fe03f-1/` (git-ignored; label `orientation only, profile=balanced, governor=powersave`, `--reference 5ad1091fd181`). It is not a result and is not committed.
`./run_benchmarks.sh check runs/suite-unoptimized-c597bd5fe03f-1` (exit 1):

* 12 items `ran`: `build`, `env-capture`, the six `validate-*` checks other than `noise`, `drift-start` (6 runs), `msgsize_iops` (150), `msgsize_bulk` (40), `cores_iops` (100; one flagged run set aside and taken again).
* 1 `failed`: `validate-noise` (exit 1 after 2 attempts, as designed: failed once more, recorded, the suite went on). It is a **measurement outcome, not a defect of the tool**: the check
  asks that nine repeats of the library's one-way 1 KiB point agree within 10 % range over median and it read 17.3 % and 18.5 % under the profile `balanced` (the frequency did not explain it); F-022
  records this point as bimodal under that profile (21 % over nine repeats). On the present state (`performance`) the same check passes: `python3 tools/bench/validate/validate.py noise --runs-dir <scratch>/runs --out <scratch>`,
  6.3 %, `all 1 checks passed`. In the owner's run the check can therefore fail again, depending on the state; it is read, not fixed.
* 1 `running` (interrupted): `reqresp_cores`; 88 items `pending`, each a `GAP` line, none silent. `check` shows 12 notes of those twelve items `STALE` (`ANNOTATION` lines, e.g. `msgsize_iops/unoptimized/64B` 325889 messages/s now,
  425203 when the words were written; `msgsize_bulk/unoptimized/1MiB` 0.569 against 0.752): 11 are 23 to 31 % below the manual numbers, one (`reqresp_cores/unoptimized/4`) 15 % above. The manual numbers of S1 to S4 were taken at
  `performance`, this attempt at `balanced`: the state, not a defect of the tool; the words of the stage pages are held to the numbers by design.

## 4. Coverage, proved without the long run

| Claim | Evidence (re-take) |
| --- | --- |
| `check` of a partial directory names every missing item as a gap | the directory of section 3: 88 `GAP ... no outcome recorded (the suite did not reach it)` lines and `GAP reqresp_cores: outcome 'running'`; the interrupted smoke run likewise; `python3 tests/bench/test_suite.py` (`test_check_texts`) |
| The manifest covers every sweep S1 to S9 and every point | `python3 tools/bench/suite_inventory.py --check` (`suite_inventory: ok (102 items)`: the manifest is valid, a ready sweep or one of its points that no item takes is a line, every stage S1 to S9 has items, every sweep or job a stage page runs by command has an item) and `python3 tools/selftest_suite_design.py` (`coverage_problems`) |
| Every BL-1 to BL-24 row has a producer | the same check (`every number of the baseline report (BL-n) has a producer`); the map is [suite-inventory.md](suite-inventory.md), "The numbers of the manual baseline and what produces them" (24 rows) |
| Every interpretive paragraph of the stage pages is carried | `python3 tools/bench/annotations_coverage.py --check` (319 notes, 242 blocks read, 0 not carried) |
| The plan is the whole baseline | `./run_benchmarks.sh plan`: `102 items: 87 to run (2272 sweep runs), 11 not run (environment not confirmed), 4 not run (finding)`; the 2272 are `python3 tools/bench/plan.py --all --summary` |
| The not-run list is the manual stages' list | the 11 items `not run (environment not confirmed)` are exactly the eleven sweeps of the table of [report.md](report.md) section 7 (`reqresp_rtt`, `reqresp_loss_netns`, `loss_wide_netns`, `reqresp_heterogeneous`, `mtu_netns`, `reqresp_outstanding_netns`, `offload_iops`, `reqresp_offload`, `sockbuf_iops`, `reqresp_sockbuf`, `reqresp_outstanding_physical`) and the 4 `not run (finding)` its "not run for another reason" rows (F-020 raw UDP through the shim; F-040 `udp_mmsg` from several senders; F-039 the baselines' fan-out, two items); `suite_inventory.py --check` fails if a sweep of that table is taken by an item that does not need the owner's environment |
| The processing is deterministic and its detectors work | `python3 tests/bench/test_suite_report.py` (78 checks: golden report, the same bytes in another place, `--check`, seeded defects, stale notes, links) |

## 5. Not proved (the owner's run)

* **The full unattended run**: 87 items, 2272 sweep runs, nothing else heavy on the host, an item that fails recorded and the run going on. No run of the full profile was finished by this stage.
* **Agreement with the manual P4**: no point of the suite's own full data was compared with the committed `results/` (`compare` was shown on the committed set against itself and on smoke). Whether every point is
  inside the noise bound, and why the others are not, is the owner's data.
* The suite's report kept in `results/` (the brief's last exit criterion) is made from that run.
* The `performance` governor, the environment cycle (O-060, O-067, O-091) and so every row of the not-run list stay as the owner leaves them; with the host as it is every number is orientation only.

Ledger: O-120.

## 6. The owner's procedure for the full run

Nothing here needs root. Commit first: a dirty tree is refused (`--allow-dirty` flags every run and the report leaves them out).

1. **State.** `./run_benchmarks.sh preflight` (read only) prints the state, the label every number will carry and the commands the owner may run to turn skipped items on (`powerprofilesctl set performance`,
   `sudo cpupower frequency-set -g performance`, the namespace, offload and buffer steps: [suite-design.md](suite-design.md) section 5). Decide the state before starting; it cannot change during a run (a run
   that sees a change of power state is set aside and taken again once). The label is `results` only with mains power, profile and governor `performance`; otherwise `orientation only, profile=<p>, governor=<g>`.
   The manual baseline was taken at `performance`/`powersave` for S1 to S4 and `balanced`/`powersave` for S5 to S9 (the host's governor stayed `powersave`).
2. **Plan.** `./run_benchmarks.sh plan` must end with `102 items: 80 to run (2272 sweep runs), 11 not run (environment not confirmed), 4 not run (finding), 7 not run (off by default)` (the seven are the harness's validation checks, off by default; `plan --with-validate` ends with `87 to run` and `0 not run (off by default)`) (more items run if the cycle was done: they are listed with the command).
3. **Run.** `./run_benchmarks.sh all --reference 5ad1091fd181949ea313d01b187d5c60195a03c4 2>&1 | tee logs/suite-all.txt` (add `--with-validate` to take the harness's own checks too; without it the report says the environment was not judged; preflight, run, report, in one new directory
   `runs/suite-unoptimized-<commit12>-<n>/`; `--reference` is what makes the annotations of the stage pages apply: it records the baseline build, whose library tree `src/` and `include/` is the same as that of
   `HEAD` (`git diff --quiet 5ad1091fd181 HEAD -- src include`)). Exit 0: no item failed; 1: at least one failed (read the lines `failed` in the table at the end); 130: interrupted. After an interrupt or a stop:
   `./run_benchmarks.sh run --resume DATA` (the directory records its own arguments, `--reference` included) and then `./run_benchmarks.sh report DATA`.
4. **Check.** `./run_benchmarks.sh check DATA` (exit 0: every item `ran`, `not run (...)` with its command or `not selected`, every annotation current). Read the problem lines: `FAILED` (an item that failed twice:
   an outcome to report, e.g. `validate-noise` (taken with `--with-validate`) on a state like `balanced`, section 3), `GAP` (an item the run never reached: resume), `DATA` (a folder is missing), `ANNOTATION` (words of the stage pages written against numbers
   that moved by more than their tolerance: they are printed marked `STALE`; compare reads which way). On a state other than the manual baseline's, `ANNOTATION` lines are expected (section 3: about 30 % on `balanced`), not a tool defect.
5. **Report is stable.** `./run_benchmarks.sh report DATA --check` (exit 0, nothing written).
6. **Agreement with the manual baseline.** `./run_benchmarks.sh compare DATA results --out DATA/compare-manual.md` compares every point that exists on both sides in the same power state against the noise bound
   of its class (the larger of the two sets' bounds), and lists the points of another state under "Not compared: the states differ". Then `./run_benchmarks.sh compare DATA results --across-states --out DATA/compare-manual-across-states.md`
   compares those too, each marked `state differs`. How to read a difference (exit 1 means at least one point is outside the bound; it is not a failure of the suite):
   * S1 to S4 sweeps of `results/` were taken at `performance`/`powersave`: 22 sweeps (`blocksize_*`, `cores_iops`, `loss_wide`, `loss_wide_shim`, `msgsize_*`, `reqresp_burst_loss`, `reqresp_cores`, `reqresp_loss`, `reqresp_mixed_*`,
     `reqresp_outstanding_mtu1500`, `reqresp_outstanding_mtu9000`, `reqresp_read_outstanding`, `reqresp_write_outstanding`, `reqresp_size`, `reqresp_size_boundary`, `tcp_buffer_iops`). If the owner's state is that, a difference there is a difference of the build or the host.
   * S5 to S9: 13 sweeps taken at `balanced`/`powersave` (`offered_load_iops`, `pattern_oneway`, `peers_iops`, `reqresp_duplication`, `reqresp_fairness_overload`, `reqresp_hold_message`, `reqresp_incast`, `reqresp_offered_load`,
     `reqresp_outage`, `reqresp_recovery_burst`, `reqresp_reordering`, `reqresp_topology`, `topology_iops`): at another profile they appear only in the `--across-states` file, and a difference there is a reason, not a finding.
   * Other reasons that are not findings: the point is a bimodal one already filed (F-022, F-030: `DATA/report/derived/anomaly-flags.md`), a finding since fixed (the register), the machine drifted (`DATA/report/derived/drift-guard.md`).
   * The checklist of the BL numbers is `DATA/report/annotations.md`: every `BL-n` note, its row, the number now and the number the words were written against. [suite-inventory.md](suite-inventory.md) maps each BL to its rows or reader. For each BL say whether it agrees.
   * A difference that none of these explains is a **finding first** (register row, witness in `tools/witnesses/`, its own commit), then the fix; a difference the state explains is written in the proof page with its reason.
7. **Keep the run.** One distinct folder, never mixed with the manual baseline's files of `results/`:

   ```
   N=<the name of DATA, e.g. suite-unoptimized-<commit12>-1>
   mkdir -p results/suite/$N
   cp runs/$N/suite.json runs/$N/preflight.txt results/suite/$N/ && cp -r runs/$N/report results/suite/$N/report
   cp runs/$N/compare-manual*.md results/suite/$N/ 2>/dev/null
   ```

   then `python3 tools/bench/suite_inventory.py --check`, `python3 tools/check_links.py` and `tools/release_voice.sh` (docs-only change), commit `results/suite/$N` and the filled-in proof page. `compare` later reads the folder as a result set
   (`./run_benchmarks.sh compare DATA2 results/suite/$N`). The raw runs stay in `runs/` (git-ignored). The manual baseline's `results/` files are not replaced.
8. **Close S13.** Fill into this page, from that run: the command, the build, the state label, the preflight output, the item outcomes (`check`'s table), the comparison with the manual results and what it says about each
   difference; amend the P5 and P6 briefs if the run changes what they may rely on.
