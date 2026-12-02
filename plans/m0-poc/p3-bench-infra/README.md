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
| [S2 Environment scripts](s2-environment-scripts.md) | `env/` scripts: network namespaces + veth pair, `tc netem` loss/delay/duplicate/reorder/rate, MTU, GSO/TSO/GRO via `ethtool -K`, socket buffer sysctl values, governor and turbo checks, CPU isolation hints. Each has `up`, `down`, `show`, and **prints every command it would run with `--dry-run`**; a `check` mode verifies the state really holds (netem parameters read back with `tc -s qdisc`). | Dry-run output reviewed; owner-run `up`/`show`/`down` cycle log pasted into the stage report; `check` fails when state differs. |
| [S3 Sweep definition (two classes)](s3-sweep-definition.md) | One TOML/YAML per sweep: variants (original / unoptimized / optimized / tcp / udp), one varied parameter, others pinned, repeats, warm-up, duration, cores, environment. Matrix of the ideas is a *list of sweep files*, not a Cartesian product (R-3). Every sweep declares its **class**: `iops` (sizes 64 B … ≤1 KiB, primary msg/s, CPU/msg, tail latency) or `bulk` (sizes 1 MiB … 64 MiB, primary goodput GB/s, CPU/byte); reports and plots for the two classes are separate and never share an axis. The baseline peers (S1) support the same two profiles (TCP framed, raw UDP, iperf2 at matching sizes). | Parser validates; unknown keys rejected; all matrix rows representable; sweep files committed. |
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
