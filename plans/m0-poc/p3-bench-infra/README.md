# P3 — Benchmark infrastructure

**Goal.** An automated, reproducible suite: one command per sweep, controlled
environment, repeated runs with warm-up, comparable baselines (TCP, UDP, MDP),
collectors, aggregation and reports. Scripts needing root are **written, not
run**; the owner runs the environment commands (host rules).

Rulings: R-3 (single-parameter sweeps first), R-4 (repeats, warm-up, identical
CPU budgets, controlled network). Primary workload: 4 KiB request/response
([Q-013](../../decisions/Q-013-primary-workload.md)): its sweep class comes first in S3, every baseline that can
answer requests supports it (S1).

## Stages

| Stage | Brief | Exit |
| --- | --- | --- |
| [S1 Baseline peers](s1-baseline-peers.md) | (a) `iperf2` wrappers for TCP and UDP; (b) `tools/bench/udp_mmsg`: raw UDP with `sendmmsg`/`recvmmsg`, fixed and batched; (c) `tools/bench/tcp_framed`: length-prefixed messages over TCP, send batching, one connection per peer pair (O-009), buffer size flag 64 B–128 KiB. All speak the same payload pattern/verification and report the same summary schema as `mdp_peer`. | Each baseline verifies payloads and drains; self-consistency (bytes sent = received on loopback). |
| [S2 Environment scripts](s2-environment-scripts.md) | `tools/env/` scripts: network namespaces + veth pair, `tc netem` loss/delay/duplicate/reorder/rate, MTU, GSO/TSO/GRO via `ethtool -K`, socket buffer sysctl values, governor and turbo checks, CPU isolation hints. Each has `up`, `down`, `show`, and **prints every command it would run with `--dry-run`**; a `check` mode verifies the state really holds (netem parameters read back with `tc -s qdisc`). | Dry-run output reviewed; owner-run `up`/`show`/`down` cycle log pasted into the stage report (**owner-run, pending**, O-067); `check` fails when state differs. |
| [S3 Sweep definition (two classes)](s3-sweep-definition.md) | One TOML/YAML per sweep: variants (original / unoptimized / optimized / tcp / udp), one varied parameter, others pinned, repeats, warm-up, duration, cores, environment. Matrix of the ideas is a *list of sweep files*, not a Cartesian product (R-3). Every sweep declares its **class**: `reqresp` (4 KiB request/response, the primary workload, first), `iops` (sizes 64 B … ≤1 KiB, primary msg/s, CPU/msg, tail latency) or `bulk` (sizes 1 MiB … 64 MiB, primary goodput GB/s, CPU/byte); reports and plots for the classes are separate and never share an axis. The baseline peers (S1) support the same two profiles (TCP framed, raw UDP, iperf2 at matching sizes). | Parser validates; unknown keys rejected; all matrix rows representable; sweep files committed. |
| [S4 Runner](s4-runner.md) | `tools/bench/run.py`: reads a sweep, brings up the environment (calls `env/` — refuses if `check` fails), pins cores with `taskset`, starts peers, collectors (`pidstat`, `ss -tin`/`-uam`, `nstat`, `perf stat`/`perf record` optional), warms up, measures, drains, tears down; writes `runs/<sweep>/<run-id>/` (git-ignored) with raw outputs, environment fingerprint (kernel, governor, CPU model, NIC, git commit, build flags, dirty flag) and the verdicts of P2. | A dry run on loopback reproduces numbers within the sweep's stated spread across two invocations; a run with a dirty tree is flagged in its fingerprint. |
| [S5 Aggregation and reports](s5-aggregation-reports.md) | `tools/bench/report.py`: per-point median, spread (min/max and IQR), repeat count, flagged ineligible runs (failed verdict, missing collector, governor not performance); results tables committed under `results/`; plots (throughput vs parameter, latency–throughput curves, CPU efficiency) as source + rendered files with hash stamp. | Same raw runs → byte-identical results and plots (`--check`). |
| [S6 Validation of the harness](s6-harness-validation.md) | Known-answer checks: calibrate with a trivial echo of known cost; verify netem loss reads back as configured (count drops); verify core placement from `/proc`; verify warm-up removal changes the number only when the system is not in steady state. A harness that cannot reproduce itself blocks P4. | Report with the checks and their output. |
| [S7 Close](s7-close.md) | Matrix coverage table: each row of the ideas' table → sweep file → status (ready / needs owner hardware / out). | Owner-readable; gate green (sweep parser tests, report `--check`, shell lint of `env/`). |

## Matrix handling

Sweep files cover, one parameter at a time: message size (64 B–4 MiB), MTU
(576/1500/9000/65536), loss (0–90 % list), RTT (native, 0.1–50 ms), peers
(1–64), cores (1–unrestricted), socket buffers (128 KiB–16 MiB), topology,
traffic pattern, offered load (10 %–overload), offloads on/off, TCP buffer;
environments loopback, veth/netns, physical (O-005). Additional scenarios:
duplication, reordering, burst loss, temporary outage, peer failure and
reconnect, heterogeneous conditions — as netem recipes plus a driver for outage
and kill/restart.

## Rules

- Raw runs are git-ignored; sweep files, scripts, `results/` and reports are
  committed.
- CI verdicts never read a clock: bench assertions live in ignored tests run
  only on the designated host; the gate runs parsers, dry-runs and `--check`.
- A result without its environment fingerprint is not a result.

## Evidence

### S1 Baseline peers

Done. Baselines in [tools/bench/](../../../tools/bench/README.md): `udp_mmsg`, `tcp_framed` (C++23, built with the tree,
sharing `peer_common` with `mdp_peer`; `tools/check_baselines.sh` holds that they use nothing of the library), `iperf.py`
(iperf 2.2.1 here), pair driver `baseline.py` (run record with the collectors; verdicts by `mdp_peer --evaluate`).
Defaults O-062..O-065. Self-tests: `meson test -C build bench` (every flag, both profiles, one-way and request/response, a
corrupted byte caught by the integrity verdict at the receiver and absent from the control run, run records validate,
iperf2 parser and absence), no timing assertion. Found on the way: collectors put an `ss` field inside an unavailable
`sockets` figure of a process without UDP sockets (fixed, tested).

One short run per baseline and profile, loopback, **orientation only, profile=balanced** (AC on); not a result:

```
$ tools/bench/baseline.py udp_mmsg --profile iops --count 20000 --rate 20000
sender udp_mmsg: messages_per_s = 20001.2 msg/s (wire rate); exit 0
receiver udp_mmsg: messages_per_s = 20001 msg/s (wire rate); exit 0
written to OUT (run.json, series.csv): eligible for goodput claims
$ tools/bench/baseline.py udp_mmsg --profile bulk --count 20 --rate 50
sender udp_mmsg: payload_gbytes_per_s = 0.0551897 GB/s (wire rate); exit 0
receiver udp_mmsg: payload_gbytes_per_s = 0.0519181 GB/s (wire rate); exit 0
written to OUT (run.json, series.csv): eligible for goodput claims
$ tools/bench/baseline.py tcp_framed --profile iops --count 100000
sender tcp_framed: messages_per_s = 440621 msg/s (wire rate); exit 0
receiver tcp_framed: messages_per_s = 440848 msg/s (goodput); exit 0
written to OUT (run.json, series.csv): eligible for goodput claims
$ tools/bench/baseline.py tcp_framed --profile bulk --count 50
sender tcp_framed: payload_gbytes_per_s = 1.27224 GB/s (wire rate); exit 0
receiver tcp_framed: payload_gbytes_per_s = 1.29466 GB/s (goodput); exit 0
written to OUT (run.json, series.csv): eligible for goodput claims
$ tools/bench/baseline.py tcp_framed --profile iops --pattern reqresp --size 4KiB --outstanding 64 --count 20000
sender tcp_framed: messages_per_s = 95196.4 msg/s (goodput); exit 0
receiver tcp_framed: messages_per_s = 95453.3 msg/s (goodput); exit 0
written to OUT (run.json, series.csv): eligible for goodput claims
$ tools/bench/baseline.py iperf_tcp --profile iops --size 1024 --count 200000
sender iperf2: messages_per_s = 454824 msg/s (wire rate); exit 0
receiver iperf2: messages_per_s = 466816 msg/s (wire rate); exit 0
written to OUT (run.json, series.csv): NOT eligible for goodput claims
$ tools/bench/baseline.py iperf_tcp --profile bulk --count 200
sender iperf2: payload_gbytes_per_s = 6.36735 GB/s (wire rate); exit 0
receiver iperf2: payload_gbytes_per_s = 6.81048 GB/s (wire rate); exit 0
written to OUT (run.json, series.csv): NOT eligible for goodput claims
$ tools/bench/baseline.py iperf_udp --profile iops --size 1024 --duration 1s --rate-bps 500e6
sender iperf2: messages_per_s = 61040.3 msg/s (wire rate); exit 0
receiver iperf2: messages_per_s = 61045 msg/s (wire rate); exit 0
written to OUT (run.json, series.csv): NOT eligible for goodput claims
$ tools/bench/baseline.py iperf_udp --profile bulk --duration 1s --rate-bps 1e9
sender iperf2: payload_gbytes_per_s = 0.125044 GB/s (wire rate); exit 0
receiver iperf2: payload_gbytes_per_s = 0.125058 GB/s (wire rate); exit 0
written to OUT (run.json, series.csv): NOT eligible for goodput claims

$ tcp_framed with --inject-corruption 50 (negative test)
sender exit 1 receiver exit 1
  sent 0 (confirmed 0, lost 0)  received 301 verified 294  mismatches 6 duplicates 0 missing 6
  verdicts: integrity fail, unique_delivery fail, loss_accounting pass, bounded_memory unavailable, eventual_completion pass, no_library_failure pass, clock_sane pass; INELIGIBLE for goodput claims
  FAILED: 6 messages failed verification; 6 messages missing
```

### S2 Environment scripts

Written, owner-run cycle pending (O-067, defaults O-068, O-069): [tools/env/README.md](../../../tools/env/README.md), the
stage notes in [s2-environment-scripts.md](s2-environment-scripts.md). Held without root by
`python3 tests/env/test_env_scripts.py` (gate step): lint, dry-run goldens, `check` against canned state, no command that
changes anything reached.

### S3 Sweep definition

Done. [tools/bench/README.md](../../../tools/bench/README.md) ("Sweeps"): TOML files in `tools/bench/sweeps/` (O-070), strict
parser `tools/bench/sweep.py`, expansion `tools/bench/plan.py` (`--dry-run`, `--json`, `--summary`), the matrix as data
`sweeps/matrix.toml` and the generated [COVERAGE.md](../../../tools/bench/sweeps/COVERAGE.md) (`tools/bench/coverage.py`, in
`tools/generators.list`). 41 files: 26 of class `reqresp` (the Q-013 files first: `--outstanding` 1 to 4096 in the MTU 9000 / 4 KiB
and MTU 1500 / 1 KiB forms, the read and write forms, loss 0 / 0.1 / 1 / 5 % by the filter and by netem, N:1 incast, the 64 and
256 MiB transfer, recovery after a burst, 4096 against 4160, and one file per further row of the ideas), 13 `iops`, 2 `bulk`.
Defaults O-070..O-074. Held by `python3 tests/bench/test_sweep.py` and `tools/bench/plan.py --all --check` (gate step "sweep
files") and by `tools/bench/coverage.py --check` (generators): units, every committed file, one case per rule of the format,
the plans against the flags of the built programs and against the `--dry-run` of `tools/env`, every
entry of the matrix covered by what some file varies or out with its reason (MTU 576). No timing assertion.

```
$ tools/bench/plan.py --all --summary | head -3
cores_iops                         iops     ready                 cores         5 points x 5 variants x 5 repeats =  125 runs
loss_wide                          iops     ready                 loss         12 points x 1 variants x 5 repeats =   60 runs
loss_wide_netns                    iops     needs_owner_hardware  loss         12 points x 3 variants x 5 repeats =  180 runs
$ tools/bench/plan.py tools/bench/sweeps/reqresp_read_outstanding.toml --dry-run | sed -n 1,11p
reqresp_read_outstanding/unoptimized/outstanding=1/r1  [reqresp, ready]
  labels: loopback-only, loopback
  cpu budget: 4, duration 10s, warm-up 2s, seed 1
  environment loopback
    check    tools/env/loopback.sh check
    check    tools/env/cpu.sh check
  build: tools/bench_build.sh
  resp (responder): '{mdp_peer}' --listen '{listen:resp}' ... --block-size 4KiB --config ... --pattern reqresp --expect-sources 1 --answer-size 4096
  req (requester): '{mdp_peer}' --listen '{listen:req}' ... --pattern reqresp --size 64 --duration 10s --warmup 2s --seed 1 --dest '{addr:resp}' --outstanding 64
$ tools/bench/coverage.py --check
coverage: ok
```

`mdp_peer --answer-size` (read form: `--size 64` at the requester, `--answer-size 4KiB` at the responder; write form the
reverse), scenario `answer_size` of `tests/peer/run_peer_tests.py` and its refusals. A run of the read form, 5000 requests with
64 B requests and 4 KiB answers: requester `responses_received` 5000, `rx_verified_bytes` 20480000 (5000 x 4096), responder
`rx_verified_bytes` 320000 (5000 x 64), both sides eligible with no verdict failed.

### S4 Runner

Done. [tools/bench/README.md](../../../tools/bench/README.md) ("Runner"): `tools/bench/run.py SWEEP` refuses a run whose `tools/env`
check does not hold (a network row: `needs owner environment`), records the power state and marks every run `orientation_only`
unless the host is on mains power in the performance profile with the performance governor (never changes it), pins every
process to the run's CPU set with `taskset` behind `setpriv --pdeathsig KILL`, attaches the collectors, runs the drivers
(`calibrate`, `restart`; `outage` written, `heterogeneous` refused), kills every child on any error, writes
`runs/<sweep>/<run-id>/` (git-ignored: `status.json`, `bench.json`, `plan.json`, `commands.txt`, `run.json`, `series.csv`, logs)
with the fingerprint (dirty flag included), the verdicts and a `bench` section (flags, eligibility), and skips complete runs
when run again. Defaults O-075..O-081. Held by `meson test -C build bench_runner` (stand-in peer for the orchestration, the real
programs for the structure of the record), no timing assertion.

Exit criteria, on this host (AC on, profile `balanced`, governor `powersave`: **orientation only, not results**; the sweep is
shortened by `--quick`, which every run records and flags):

```
$ tools/bench/run.py reqresp_outstanding_mtu9000 --quick --only value=16,256 --runs-dir /tmp/inv/A    # invocation A, 18 runs
$ tools/bench/run.py reqresp_outstanding_mtu9000 --quick --only value=16,256 --runs-dir /tmp/inv/B    # invocation B, 18 runs
$ tools/bench/run.py reqresp_outstanding_mtu9000 --compare /tmp/inv/A/reqresp_outstanding_mtu9000 /tmp/inv/B/reqresp_outstanding_mtu9000
variant      value    invocation A: median (n, spread) invocation B: median (n, spread)      A vs B   limit
tcp_framed   16              87611.1 (3,   3.8%)        89925.9 (3,   1.3%)       2.61%     10%  within
tcp_framed   256            102129.1 (3,   0.2%)       102255.6 (3,   1.0%)       0.12%     10%  within
udp_mmsg     16             121721.4 (3,   5.8%)       126634.5 (3,  15.0%)       3.96%     10%  within
udp_mmsg     256            131684.9 (3,   0.2%)       131447.6 (3,   0.5%)       0.18%     10%  within
unoptimized  16              11314.4 (3,   5.6%)        11650.0 (3,   2.6%)       2.92%     10%  within
unoptimized  256             85152.0 (3,   1.0%)        85888.3 (3,   1.3%)       0.86%     10%  within
two invocations of reqresp_outstanding_mtu9000: agree within range_over_median 10%
```

Both invocations ran on the clean tree (every run: `ORIENTATION ONLY`, flags `power_state`, `quick_override`, not eligible). The
medians of the 3 repeats of the two invocations agree at every point within the sweep's 10 % (the largest difference 3.96 %, `udp_mmsg`
at 16 outstanding, whose repeats themselves spread 15 % in B: the comparison is of medians). A short run is noisy: this is the
reproducibility of the harness on a `balanced` laptop, not a measurement.

A run with a dirty tree (an uncommitted edit of a tracked file), `--only variant=unoptimized --only value=16 --only repeat=1`:

```
tree 99bed323dbf2 DIRTY (flagged in every run)
fingerprint.git = {'available': True, 'commit': '99bed323dbf225deb6185f31c6107c459c131660', 'dirty': True}
fingerprint.label = orientation only: profile=balanced, ac=True, governor=powersave
bench.flags = ['dirty_tree', 'power_state', 'quick_override']
```

The test builds the same from temporary repositories (clean and modified) and also holds the broken peer (`mdp_peer
--corrupt-rate`: integrity verdict failed, `verdict_failed`, ineligible, record still valid), the kill of the runner (SIGKILL:
the kernel kills both processes; SIGTERM: exit 130, run `incomplete`; a crashed or hung run: children killed) and the refusals:

```
$ tools/bench/run.py reqresp_outstanding_netns --only variant=unoptimized --only value=1 --only repeat=1 --runs-dir /tmp/r
[1/1] unoptimized.outstanding=1.r1.14e2a36214: REFUSED: needs owner environment (O-067): tools/env/netns.sh --mtu 9000 check differs (exit 1): FAIL: namespace mdp-a is absent
reqresp_outstanding_netns: 1 refused
exit 0
$ tools/bench/run.py reqresp_outstanding_mtu9000 --require-performance --only variant=unoptimized --only value=16 --only repeat=1
[1/1] unoptimized.outstanding=16.r1.c037457c94: REFUSED: environment check failed: tools/env/loopback.sh check differs (exit 1): FAIL: governor is powersave x32, expected performance on every online CPU; set it: cpupower frequency-set -g performance (as root)
reqresp_outstanding_mtu9000: 1 refused
[1/8] unoptimized.heterogeneous=none.r1.c7de63f704: REFUSED: needs owner environment (O-067): tools/env/netns.sh --mtu 9000 check differs (exit 1): FAIL: namespace mdp-a is absent
[2/8] tcp_framed.heterogeneous=none.r1.525c00f2df: REFUSED: needs owner environment (O-067): tools/env/netns.sh --mtu 9000 check differs (exit 1): FAIL: namespace mdp-a is absent
[1/1] unoptimized.outstanding=1.r1.8b0f174d0f: REFUSED: physical environment: the hosts are the owner's (O-005); the runner starts no process on another host
```

### S5 Aggregation and reports

Done. [tools/bench/README.md](../../../tools/bench/README.md) ("Report"): `tools/bench/report.py RUNS --out DIR [--orientation] [--check]`.
A run counts only with no flag and no failed verdict; `--orientation` lets in the two orientation flags, labelled; a damaged record
is reported and fails the command. Plots are `.plot.json` sources and matplotlib `.svg` pictures stamped with the source hash (O-082).
Defaults O-082..O-086. Held by `python3 tests/bench/test_report.py` (gate step) and by `--check` over the committed synthetic
fixtures `tests/bench/fixtures/` in `tools/generators.list`; no timing assertion.

One short loopback sweep (`--quick`: 3 s, 3 repeats; 18 runs), **orientation only, profile=balanced** (AC on, governor
`powersave`); not a result, and not committed:

```
$ tools/bench/run.py reqresp_outstanding_mtu9000 --quick --only value=16,256 --runs-dir /tmp/real
$ tools/bench/report.py /tmp/real --out /tmp/res
reqresp_outstanding_mtu9000        class reqresp  6 points; runs: 0 used, 18 excluded, 0 not run, 0 damaged
$ tools/bench/report.py /tmp/real --out /tmp/res --orientation
reqresp_outstanding_mtu9000        class reqresp  6 points; runs: 18 used, 0 excluded, 0 not run, 0 damaged; ORIENTATION ONLY
$ tools/bench/report.py /tmp/real --out /tmp/res --orientation --check
report: ok (12 files, 1 sweeps)
```

The first form leaves every run out (`power_state`, `quick_override`) and lists them; the second is the page below (the points table
of `reqresp_outstanding_mtu9000.md`, every row `orientation only`):

| value | variant | status | runs used / read | median | min .. max | IQR (q1 .. q3) | spread | rtt p50 us | rtt p99 us | rtt p99.9 us | cpu ns per request | commit |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 16 | tcp_framed | orientation only | 3 / 3 | 87566 | 84742 .. 91031 | 86154 .. 89299 | 7.2% | 114.7 | 213.0 | 294.9 | 16003 | d21586de09ae |
| 256 | tcp_framed | orientation only | 3 / 3 | 101946 | 101871 .. 102215 | 101908 .. 102081 | 0.3% | 1573 | 1835 | 2884 | 15518 | d21586de09ae |
| 16 | udp_mmsg | orientation only | 3 / 3 | 127071 | 127014 .. 127199 | 127043 .. 127135 | 0.1% | 106.5 | 196.6 | 196.6 | 14817 | d21586de09ae |
| 256 | udp_mmsg | orientation only | 3 / 3 | 131629 | 131616 .. 131754 | 131622 .. 131692 | 0.1% | 1049 | 1966 | 1966 | 14277 | d21586de09ae |
| 16 | unoptimized | orientation only | 3 / 3 | 11436 | 11220 .. 11598 | 11328 .. 11517 | 3.3% | 1311 | 2598 | 2607 | 85195 | d21586de09ae |
| 256 | unoptimized | orientation only | 3 / 3 | 85648 | 85333 .. 85695 | 85491 .. 85672 | 0.4% | 2884 | 4194 | 4719 | 26714 | d21586de09ae |

### S6 Harness validation

Done. Report with the commands and their output: [harness-validation.md](harness-validation.md); scripts `tools/bench/validate/`
([tools/bench/README.md](../../../tools/bench/README.md), "Validation of the harness"); gate step `tests/bench/test_validate.py`
(structure and deterministic counts, no clock). Defaults O-087..O-093. All numbers **orientation only, profile=balanced** (AC on):

| Check | Result |
| --- | --- |
| Calibration (a responder of known cost, `--work-ns`) | the configured cost per request is recovered within 5.8 % (CPU) and 2.9 % (rate) of S; CPU equals `/proc` read independently |
| Loss read-back, no root | library filter 18 of 18 peer counts and shim 10 of 10 directions within 5 sd of 1, 5, 20 %; the shim's counts equal its seed's replay; the report's throughput kept equals the hand computation |
| Loss read-back, netem (root) | `tools/bench/validate/netem_readback.py` written, dry run held by the gate, **owner-run pending** (O-067, O-089) |
| Core placement | `Cpus_allowed_list` and threads' CPUs from `/proc` are the budget; short CPU lists and offline CPUs are refused |
| Warm-up | steady stub: with and without warm-up agree (8832 / 8827 req/s); ramp stub: -27 % without, equal to the known 6422 within 0.3 % |
| Reproducibility | all 8 points agree in the last take; one point (library, one-way 1 KiB) failed once (16.9 %) and ranges 21 % over nine repeats: F-022, taken as the system's noise (O-093) |

Found on the way: F-019 (the plans started the loss shim with a duration it cannot read: fixed, in the gate), F-020 (raw UDP rows of
`loss_wide_shim` fail by timeout), F-021 (one-way flood failed `bounded_memory`: fixed afterwards, the verdict explains the library's confirmation entries, O-094),
F-022 (the noisy point). F-020 and F-022 are open and the owner's (O-090, O-093); the validation is to be run again on the
`performance` profile before P4-S1 (O-091).

### S7 Close

Done. Report with the coverage table, the validation verdict, the example sweeps, what the harness cannot do, the owner's commands and the
findings: [report.md](report.md). The coverage table is generated (`python3 tools/bench/coverage.py --summary`, the same text opens
[COVERAGE.md](../../../tools/bench/sweeps/COVERAGE.md); held by `coverage.py --check` and `python3 tests/bench/test_sweep.py`): the primary
workload's files first, each row of the ideas' table by status, what the owner provides (O-067, O-005). The guide from a clean tree to a
sweep's table is the top of [tools/bench/README.md](../../../tools/bench/README.md) (plan, coverage, `--dry-run`, `--quick`, full run,
report); its commands are the ones the report's example sweeps were taken with. Defaults O-096..O-098. F-023 reproduced and its cause shown
(witness `tools/witnesses/F-023`), not fixed.

**Phase exit.** P1-S1 to P3-S6 criteria are evidenced above and in the report (section 1); the owner-run environment cycle (O-067), the
MTU script (O-061), the netem read-back (O-089) and the `performance` profile (O-060) are pending and are the owner's (report, section 6).
Found and left open at the close: F-020 (O-090), F-022 (O-093), F-023 (O-098), the owner questions O-079 and O-095.

