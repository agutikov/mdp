#!/usr/bin/env bash
# The gate: every per-commit check, in order. Fails on the first failure.
set -euo pipefail
cd "$(dirname "$0")"

step() { echo; echo "=== $* ==="; }

step "build (warning_level=3, src_warnings=gate)"
[ -f build/build.ninja ] || meson setup build -Dwarning_level=3 -Dsrc_warnings=gate
meson configure build -Dwarning_level=3 -Dsrc_warnings=gate -Dcpp_std=c++23 >/dev/null
ninja -C build

step "no mutable global state in the library"
tools/check_no_globals.sh

step "no direct printing in the library"
tools/check_no_stdio.sh

step "no hand-made logging code in the library (spdlog only)"
tools/check_no_custom_logger.sh

step "no traffic generation in the library"
tools/check_no_traffic_generation.sh

step "no std::vector of raw bytes (mdp::buffer / spans)"
tools/check_no_byte_vectors.sh

step "sizes of the library: every number of include/mdp/ and src/mdp/ is the default of a configuration key or listed with its reason (tools/size_constants.txt), and the sizes page agrees; self-test (tests/sizes): a new hardcoded size of every kind is caught, a listed one passes, a changed or removed one fails"
tools/check_sizes.py --check
python3 tests/sizes/test_check_sizes.py

step "mdp_peer and the examples see only the public headers"
tools/check_public_headers.sh

step "the baselines (tools/bench) use nothing of the library"
tools/check_baselines.sh

step "format"
if command -v clang-format >/dev/null; then
    find include src tests tools/bench -type f \( -name '*.cc' -o -name '*.h' -o -name '*.hpp' \) \
        -print0 | xargs -0 clang-format --dry-run --Werror
else
    echo "SKIPPED: clang-format not installed; format check NOT run" >&2
fi

step "warnings of src/ with clang++ (-Dsrc_warnings=gate; every other build of the gate is g++)"
tools/review.py warnings --gate

step "clang-tidy (.clang-tidy): no check has a finding in src/; one listed as open in tools/review.toml still has to have one"
tools/review.py tidy --gate

step "cppcheck over src/ include/: the same for its ids"
tools/review.py cppcheck --gate

step "unused symbols of include/ and src/ (needs build/): none, or marked with the reason it stays"
tools/review.py unused --gate

step "review tools (tests/review): the unused-symbol check passes a tree with everything used and names a seeded unused constant and a seeded symbol of every other kind; the gate of tools/review.py on made-up findings"
python3 tests/review/test_review_tools.py

step "tests"
meson test -C build --print-errorlogs --no-suite heavy

for cfg in "asan:address,undefined" "tsan:thread"; do
    dir=build/${cfg%%:*}
    san=${cfg#*:}
    step "tests under sanitizer $san"
    if [ -f $dir/build.ninja ]; then
        meson configure $dir -Dbuildtype=debug -Dwarning_level=3 -Dsrc_warnings=gate -Dcpp_std=c++23 -Db_sanitize=$san -Db_lundef=false >/dev/null
    else
        # debug: the sanitizer reports need symbols and every frame
        meson setup $dir -Dbuildtype=debug -Dwarning_level=3 -Dsrc_warnings=gate -Db_sanitize=$san -Db_lundef=false
    fi
    ninja -C $dir
    meson test -C $dir --print-errorlogs --no-suite heavy
done

step "trace build (-Dmdp_trace=true): trace lines exist and are logged"
if [ -f build/trace/build.ninja ]; then
    meson configure build/trace -Dwarning_level=3 -Dsrc_warnings=gate -Dcpp_std=c++23 -Dmdp_trace=true >/dev/null
else
    meson setup build/trace -Dwarning_level=3 -Dsrc_warnings=gate -Dmdp_trace=true
fi
ninja -C build/trace
meson test -C build/trace --print-errorlogs logging stats

step "allocation counter build (-Dcount_allocs=true): the counter, the allocation collector, the metric runs with it"
if [ -f build/alloc/build.ninja ]; then
    meson configure build/alloc -Dwarning_level=3 -Dsrc_warnings=gate -Dcpp_std=c++23 -Dcount_allocs=true >/dev/null
else
    meson setup build/alloc -Dwarning_level=3 -Dsrc_warnings=gate -Dcount_allocs=true
fi
ninja -C build/alloc
meson test -C build/alloc --print-errorlogs timing_alloc collect_allocs metrics_runs

step "mutation build (-Dmutations=true): each mutation is caught by its verdict; the default build contains no mutation code"
if [ -f build/mutation/build.ninja ]; then
    meson configure build/mutation -Dwarning_level=3 -Dsrc_warnings=gate -Dcpp_std=c++23 -Dmutations=true >/dev/null
else
    meson setup build/mutation -Dwarning_level=3 -Dsrc_warnings=gate -Dmutations=true
fi
ninja -C build/mutation
meson test -C build/mutation --print-errorlogs mutation verdict_fixtures verdicts
tools/check_no_mutations.sh build build/mutation

step "udp_shim invariance (drop probability 0 changes nothing)"
python3 tools/udp_shim.py --selftest

step "invariance (original build vs this build, loss-robust, one run each, and this build with the size keys all at their smallest and all at their largest value)"
python3 tools/invariance/run.py --repeat 1 --sizes corners

step "owner-run scripts (tools/env): bash -n, shellcheck (loud skip when absent), --dry-run listings against reviewed goldens, check against canned state; the gate never runs them for real"
python3 tests/env/test_env_scripts.py

step "sweep files (tools/bench/sweeps): parser rejections, every file expands to run plans, plans against the programs' flags and the env scripts' --dry-run, every row of the matrix covered or out"
python3 tests/bench/test_sweep.py
python3 tools/bench/plan.py --all --check

step "benchmark report (tools/bench/report.py): statistics by hand, every exclusion reason, orientation labels, damaged records, byte-identical reruns, class separation; the committed fixture results are checked with the generators"
python3 tests/bench/test_report.py

step "noise bound (tools/bench/noise.py, lib/noisebound.py), ceilings.py and extras.py: the bound from runs of known spreads and drifts by hand, the confirming take, the file read back and every refusal, the committed results/noise.json valid; the calibration and ceiling tables from synthetic runs, extras.py counting the runs as ceilings.py does and agreeing with the report's median"
python3 tests/bench/test_noise.py

step "loss tools (tools/bench/stalls.py, unfinished.py): the stalled share, the longest stall and the lowest sample by hand on synthetic series, the transfer's goodput, the failed runs' sender records, the loss filter on the transfer's sender"
python3 tests/bench/test_loss_tools.py

step "overload tools (tools/bench/overload.py): the jain index of known shares, the offered rate, the corrected and send-time percentiles, the peaks of the verdict series and the failed verdicts of synthetic records by hand; the fairness sweep's plan"
python3 tests/bench/test_overload_tools.py

step "scaling tools (tools/bench/scaling.py): the utilization of a thread and of the budget, the first saturated resource, the jain index and the smallest and largest source, the peer table and confirmation state of the responders, runs under two profiles kept apart, of synthetic records by hand"
python3 tests/bench/test_scaling_tools.py

step "recovery tools (tools/bench/recovery.py): the retransmission timer's schedule, the rounds a burst hits, the end of an outage, the shape of a series (baseline, lowest sample, time below half, longest quiet stretch and where it ends) by hand; the shim's hold of one request (udp_shim.py --selftest, above)"
python3 tests/bench/test_recovery_tools.py

step "harness validation (tools/bench/validate): the deterministic part, structure only: the binomial bound a read-back loss is judged by, the shim's seeded drop counts, the netem read-back's dry run and verdicts, the stub of known cost, the recovered-cost arithmetic, the /proc observer against the collectors, core placement through the runner; the validation runs that read the clock are by name (validate.py), never here"
python3 tests/bench/test_validate.py

step "process-file checks (tools/check_links.py, check_findings.py, baseline_builds.py): a missing link target, an unresolved finding without a witness, a limitation row without a finding id and library trees that differ between the commits of the baseline runs are each found in a tree built by the test; then every relative link of the plan, docs and results pages resolves, every unresolved finding has a witness, and the P4 report's limitation table is the register's unresolved findings"
python3 tools/selftest_plan_checks.py
tools/check_links.py
tools/check_findings.py
[ ! -f plans/m0-poc/p4-baseline/report.md ] || tools/check_findings.py --report plans/m0-poc/p4-baseline/report.md

step "benchmark suite design (tools/bench/suite.toml, lib/suite_manifest.py, suite_inventory.py): the manifest's rules, the coverage of the sweep files, the label and status of an item on a host, plan, check and preflight texts, the inventory's checks of results/, the profile folders and the baseline report's numbers, each shown by an input built here; the committed inventory and the design page's examples are held by the generators"
python3 tools/selftest_suite_design.py

step "benchmark suite collection (tools/bench/suite.py, run_benchmarks.sh): the smoke profile whole on the fixtures (the real runner's smoke override with a stand-in peer, every run flagged and never eligible, the directory accepted by check, a second run that does nothing, --redo); with a stand-in runner: a suite killed halfway and resumed, a failed item run twice and recorded, a flagged run set aside and retaken once, an item not run for its environment and then taken, a finding's skip and --include-skipped, the refusals (dirty tree, manifest, commit, profile, variants), the variants and group filters; a command ended by Ctrl-C (the item `interrupted`, exit 130, not retried, not `failed`: F-052); the validation checks off by default (`not run (off by default)` accepted by check and the report, `--with-validate`, an item named runs, a group does not name its items, the alone items out of the --jobs schedule); --jobs (refused at the full scale, lanes of CPUs of their own, what runs alone and what waits for what, the state file whole under many writers, a parallel run interrupted and resumed in the same lanes); the profile selection over synthetic runs and the profile items' takes; check's problems; nothing reads a clock"
bash -n run_benchmarks.sh
python3 tests/bench/test_suite.py

step "benchmark suite processing (tools/bench/suite.py report and compare, lib/suite_report*.py, the annotations): the report of a made-up data directory equals the committed golden and is the same in another place, --check fails on an edited table, page or extra file; the detectors on seeded defects (a bimodal point, an ineligible run, a flagged run, a point of another build, a drift between the reference points), the crossover with its interval, the label on every file, a directory with no label refused; stale notes (a moved number, a row gone, a section missing, a closed finding, none for a sweep that did not run, none for another build) and a number with no source row fail check; the ranking over made-up profile folders; compare (inside, outside, states, results folder, not a result set); then the annotations carry every interpretive paragraph of the stage pages that still exist"
python3 tests/bench/test_suite_report.py
python3 tools/bench/annotations_coverage.py --check >/dev/null

step "benchmark suite guide (tools/bench/README.md, tests/bench/test_suite_guide.py): the guide's commands marked for the test are run (preflight, plan, the smoke profile, check, report, resume, compare, a second build under another label) on the suite tests' fixtures and exit 0; the owner's commands are accepted by the suite's own argument parser; the root commands are the manifest's; no block with a run_benchmarks.sh line is left unmarked"
python3 tests/bench/test_suite_guide.py

step "release voice"
tools/release_voice.sh

step "generators"
while read -r g; do
    case "$g" in ''|'#'*) continue ;; esac
    echo "$g --check"
    $g --check
done < tools/generators.list

step "gate honesty"
tools/check_gate.sh

echo; echo "run_tests.sh: all steps passed"
