# Guide: from nothing to a sweep's table

The pieces below (baselines, sweeps, runner, report, validation) in the order one uses them. Everything is run from the
repository root; nothing here needs root. What needs root is the owner's environment (`tools/env/README.md`, "The owner's
cycle"): a sweep that needs it is refused by the runner with the reason.

```
meson setup build && ninja -C build                   # once; the sweeps' programs (mdp_peer, tcp_framed, udp_mmsg) are built by the runner itself
python3 tools/bench/plan.py --all --summary           # every committed sweep: class, status (ready or needs_owner_hardware), points x variants x repeats
python3 tools/bench/coverage.py --summary             # which sweep covers which row of the benchmark matrix; what the owner has to provide
python3 tools/bench/run.py tools/bench/sweeps/reqresp_outstanding_mtu9000.toml --dry-run --only variant=unoptimized --only value=64 --only repeat=1
                                                      # one run planned, nothing started: environment checks, the CPUs, the build, every command line
python3 tools/bench/run.py reqresp_outstanding_mtu9000 --quick --only value=16,256 --runs-dir /tmp/runs      # a short look (3 s, 3 repeats), flagged, never a result
python3 tools/bench/run.py reqresp_outstanding_mtu9000                              # the whole sweep, into runs/ (git-ignored); run again: complete runs are skipped
python3 tools/bench/report.py runs --out results                                    # tables and plots of the runs that count (add --orientation to see the others, labelled)
```

Before a measurement that is to be a result: AC power and `/sys/firmware/acpi/platform_profile` `performance` (the runner reads them,
labels every run `orientation only` when they are not so, and never changes them; `--require-performance` refuses instead), and no
other work on the host (a run records the load of its CPUs and flags a neighbour). A sweep name or a path to its `.toml` is the same
to `run.py`. `--only variant=A,B value=V,W repeat=N` runs a part. A run with an uncommitted change in the tree is flagged
`dirty_tree` and the report leaves it out. How to read a result page: "Report" below; what a run is worth: "Runner".

# Baselines

What MDP is measured against, on the same payloads and with the same outputs as `mdp_peer`.

| Baseline | What it is | Build | Self-test |
| --- | --- | --- | --- |
| `udp_mmsg` | raw UDP, `sendmmsg`/`recvmmsg`, a message cut into datagrams of `--chunk`, `--batch` 1 (unbatched) to many; no reliability | meson target `tools/bench/udp_mmsg` | `meson test -C build bench` |
| `tcp_framed` | 4-byte length-prefixed messages over TCP, one connection per sender/receiver pair, `--batch` frames per `writev`, `--cork`, `--nodelay`, `--bufsize` 64 B to 128 KiB per `read` | `tools/bench/tcp_framed` | same |
| `iperf.py` | iperf2 (`iperf` in PATH, version 2.x) on loopback, TCP or UDP; its numbers are parsed into a run record | none | same; skipped with a message when iperf2 is absent |

Run one pair as a run record (`run.json` and `series.csv`, checked by `tools/validate_run.py`), with the collectors of
`tools/collect` attached to both processes:

```
python3 tools/bench/baseline.py tcp_framed --out /tmp/r --pattern reqresp --size 4KiB --outstanding 64 --count 20000
python3 tools/bench/baseline.py udp_mmsg   --out /tmp/r --profile bulk --count 50 --rate 100
python3 tools/bench/iperf.py tcp --out /tmp/r --size 1024 --count 100000     # or: iperf.py udp --rate-bps 1e9 --duration 5s
python3 tools/bench/iperf.py --version                                       # "unavailable (reason)" and status 3 when there is none
```

`baseline.py` finds the binaries in `build/tools/bench` (or `--bench-dir`, `MDP_BENCH_DIR`) and `mdp_peer` in
`build/src/peer` (or `--peer`, `MDP_PEER`): the verdicts of every run are judged by `mdp_peer --evaluate`, the one place
the rules are written. Exit status: 0 written and no verdict failed, 1 a verdict failed, 2 the run or the record is broken,
3 unavailable.

## What they share with mdp_peer

* the payload: header, fill and CRC-32 of `src/peer/payload.*`, the per-source sequence rules of `src/peer/verifier.*`, the
  summary, verdict evidence and CPU window of `src/peer/summary.*`, `verdicts.*`, `cpu.*`, `sampler.*`. These do not include
  the library (`tools/check_baselines.sh` holds it: the only header of `include/mdp` a baseline sees is `histogram.h`, the
  percentile estimator, and nothing links `libmdp`).
* the flags that name a load: `--pattern`, `--profile` (`iops` 64 B, `bulk` 1 MiB), `--size`, `--count`, `--duration`,
  `--outstanding`, `--rate`, `--expect-sources`, and the outputs `--json`, `--csv`, `--summary-csv`, `--verdicts`.
* `--hold`: after the outputs are written the process prints `holding` and waits for its standard input to close; `baseline.py`
  uses it so that the collectors take their last sample of a live process with its final memory (the verdicts compare it with
  the process's own last reading), whatever the load of the host.
* a corrupted-byte negative test: `--inject-corruption N` flips one bit of every Nth message after its checksum; the
  receiver's integrity verdict fails and its exit status is 1.

## What differs, and the labels

* Neither transport confirms a message. At the end of a run the receiver sends the sender a report (the number of good
  messages of its stream); the sender counts those messages as confirmed and the rest as timed out. Over loopback TCP
  nothing is lost; raw UDP loses what the socket buffers drop, and that fails `loss_accounting` honestly.
* `udp_mmsg` has no delivery guarantee: its rates are labelled `wire rate`. `tcp_framed`'s sender is `wire rate` (bytes
  handed to the kernel), its receiver `goodput` (verified).
* iperf2 does not fill, number or check the data: `verify` is false, `integrity` and `unique_delivery` are unavailable, the
  run is not eligible for goodput claims, every rate is labelled `wire rate`. A message is one write of `--size` bytes.
  The version of iperf is in the fingerprint (`tools.iperf`) and in `library_config`.
* A message is one `send()` or `receive()` of the application; `cpu_ns_per_msg` counts the responses a responder sends.

Numbers from a laptop on the `balanced` profile are orientation only (see the benchmark rules in CLAUDE.md).

# Sweeps

A sweep is one TOML file in `tools/bench/sweeps/` (Python 3.11 or later reads it with `tomllib`): variants, ONE varied
parameter, everything else pinned. The matrix of the benchmark plan is a list of such files, not a Cartesian product.

```
python3 tools/bench/sweep.py FILE...               # validate (all errors of a file, each with the table and the key)
python3 tools/bench/plan.py FILE... --dry-run      # every run: environment commands, build, processes' command lines
python3 tools/bench/plan.py --all --summary        # one line per committed file: class, status, points x variants x repeats
python3 tools/bench/plan.py FILE --json            # the same as JSON (what a runner reads)
python3 tools/bench/coverage.py [--check]          # sweeps/COVERAGE.md: each entry of the matrix -> files -> status
python3 tests/bench/test_sweep.py                  # parser, plans, matrix (gate step)
```

```toml
name = "reqresp_loss"            # the file name without .toml
description = "..."
class = "reqresp"                # reqresp | iops | bulk
status = "ready"                 # ready | needs_owner_hardware | out
reason = "..."                   # required unless ready
needs = ["O-067"]                # owner-ledger ids, required for needs_owner_hardware
labels = ["loopback-only"]       # text carried into every result of the file
variants = ["unoptimized"]       # see the table below

[vary]                           # exactly one parameter, at least two values, in this order
parameter = "loss"
values = [0, 0.1, 1, 5]          # numbers or text with units: "4KiB", "10ms", "0.1%"

[pinned]                         # every other parameter without a default; the others may be pinned too
pattern = "reqresp"
size = "4KiB"
outstanding = 64
cores = 4                        # the CPUs the processes of a run may use together: the same for every variant
mtu = 9000
block_size = "4KiB"              # MDP: also max_message_size ("max"), checksum, buildtype

[run]
repeats = 5                      # at least 3
warmup = "2s"                    # left out of the rates, shorter than the duration
duration = "10s"

[environment]
kind = "loopback"                # loopback | netns | physical
loss_via = "library"             # loopback only: library (mdp_peer's filter) or shim (tools/udp_shim.py)

[spread]                         # what two invocations of the sweep agree within
statistic = "range_over_median"  # or iqr_over_median
limit = "10%"

[collectors]                     # optional: sections of the collectors' document; process, kernel, derived always
[eligibility]                    # optional: what makes a run ineligible; verdicts always
```

Parameters (`sweep.py` `PARAMS`: unit, range and default of each): `pattern`, `size`, `answer_size`, `block_size`
(`from_mtu`: the network form of the MTU, 1 KiB at 1500, 4 KiB above), `max_message_size`, `checksum`, `buildtype`, `mtu`,
`loss`, `rtt` (`native` or a time), `peers`, `topology` (`1:1`, `N:1`, `1:N`, `N:N`; N is `peers`), `cores`, `sockbuf`,
`outstanding`, `offered_load` (percent of the closed-loop maximum the runner calibrates for the same point, `max`, or
`overload` = 150 % of it), `offload`, `tcp_buffer`, `transfer` (a large transfer to the same responder, one message at a
time), `duplication`, `reorder`, `burst_loss` (`"PCT:LEN"`), `outage`, `burst_drop` (datagrams dropped once in a burst),
`peer_restart` (seconds a killed responder stays down), `hold` (seconds one chosen request is held back: every transmission of it is dropped by `tools/udp_shim.py`, which is then on the path; `0s` holds nothing and is the reference), `heterogeneous` (named per-peer recipes).

## Classes

Reports and plots never share an axis across classes.

| Class | Result | Rules the parser holds |
| --- | --- | --- |
| `reqresp` | requests per second, round trip p50/p99/p99.9, CPU per request (the primary workload) | pattern `reqresp`, `outstanding` pinned or varied, any size |
| `iops` | messages per second, CPU per message, tail latency | pattern `uni` or `bi`, sizes 64 B to 1 KiB |
| `bulk` | goodput in GB/s, CPU per byte | pattern `uni` or `bi`, sizes 1 MiB and up |

## Variants

| Variant | What | Builds with | Takes | Label |
| --- | --- | --- | --- | --- |
| `original` | the preserved original: positional arguments `LISTEN_ADDR PORT [PEER_ADDR PORT]` only, 1 KiB datagrams, killed when the duration is over | `tools/build_original.sh` (tag `mdp-original`) | `cores` only; size 1 KiB, pattern `uni` | unreliable data, packets per second only, not verified |
| `unoptimized` | this tree, `mdp_peer` | `tools/bench_build.sh` | every parameter | |
| `optimized` | the tree with the kept optimizations (tag `mdp-optimized`) | `tools/bench_build.sh` | as `unoptimized` | not listable until the tag exists |
| `tcp_framed` | length-prefixed messages over TCP, one connection per pair | `tools/bench/tcp_framed` | no answer size, transfer, burst drop, restart; loss only from netem | goodput at the receiver |
| `udp_mmsg`, `udp_raw` | raw UDP, 32 datagrams per call, or 1 | `tools/bench/udp_mmsg` | as `tcp_framed` plus socket buffers; loss by the shim | wire rate, no reliability |
| `iperf_tcp`, `iperf_udp` | iperf2 pair driver `iperf.py` | none (iperf2 in PATH) | size, cores, socket buffer, offered load (UDP), network; one pair; UDP at most 65507 B | wire rate, not verified, not eligible |

A variant that does not honour a parameter of the sweep (a non-default pinned value or the varied one) fails the file.

## Environments and status

`loopback` (MTU 65536; `tools/env/loopback.sh check`), `netns` (`tools/env/netns.sh`, `netem.sh`, `offload.sh`, `sysctl.sh`;
the MTU is pinned or varied, at most 65535), `physical` (the owner's hosts, `description` says which). On the loopback,
loss, duplication, reordering, burst loss and an outage need `loss_via`; an MTU other than 65536 is a network form that only
the block size reproduces and the file carries the label `loopback-only`.

`ready` runs on this host without anything only the owner can set up; a file that needs namespaces, netem, offloads, a
round trip time or socket buffers above `net.core.rmem_max` is `needs_owner_hardware` (and cannot be `ready`, nor the
reverse). `plan.py --dry-run` prints the environment commands of a run (`tools/env`) and the command line of every process;
the plans of every file are checked against the flags of the built programs and against the `--dry-run` of the environment
scripts.

Rows of the matrix that are not a configuration of the library are `out` in `sweeps/matrix.toml` with their reason; the
coverage table `sweeps/COVERAGE.md` is generated (`coverage.py`), and `--check` also compares `matrix.toml` with the table of
the ideas, so a changed matrix or a file that stops covering a value fails the gate.

# Runner

`tools/bench/run.py` runs a sweep end to end: for every run of the plan (`plan.py`, repeat-major) it checks the environment, pins
the processes, attaches the collectors, warms up, measures, drains, tears down, builds the run record and says what the run is
worth. The code is `tools/bench/lib/` (`hostenv.py` the checks, power and CPUs, `procs.py` the children, `execute.py` the
processes and drivers, `runner.py` the run and the flags, `store.py` ids and state, `spread.py` the comparison).

```
python3 tools/bench/run.py reqresp_outstanding_mtu9000 --dry-run --only variant=unoptimized --only value=64 --only repeat=1
python3 tools/bench/run.py reqresp_outstanding_mtu9000 --quick --only value=16,256 --runs-dir /tmp/a    # a short invocation
python3 tools/bench/run.py reqresp_outstanding_mtu9000 --compare /tmp/a/reqresp_outstanding_mtu9000 /tmp/b/reqresp_outstanding_mtu9000
python3 tests/bench/test_runner.py [MDP_PEER TCP_FRAMED UDP_MMSG]     # held by meson test bench_runner
```

`--only variant=A,B value=V,W repeat=N` (repeatable) runs a part; values are written as in the file (`4KiB`, `500ms`) or as numbers.
`--quick` shortens the sweep to 3 s of load, 1 s of warm-up and 3 repeats; the override is in every run (`bench.quick`), a flag
`quick_override` makes the run ineligible, and the run ids differ from the full run's. `--smoke` shortens further (1 s, 0.5 s of
warm-up, 1 repeat) for the tests: every run carries the flag `smoke_override`, is never eligible, and no report counts it, not
even in orientation mode. Nothing is started by `--dry-run`; with `--read-back` it also runs the read-only `check` commands of
`tools/env` and prints `would be REFUSED: <why>` for each run the runner would refuse (never an `up` or a `down`).

## What happens to a run

1. **Refusal first.** A run is refused, with its reason printed and in `status.json`, when: the sweep is `out`; the environment is
   `physical` (the hosts are the owner's); a driver needs one network path per peer (`heterogeneous`); the CPU budget does not
   fit the host; a program is not built; or a `check` command of the plan (`tools/env`) exits non-zero (1 differs) or 3 (state
   not readable). A network row's reason starts `needs owner environment`: the runner never runs `up` or `down` (those are the
   owner's, as root), it only reads, and enters namespaces only as root when the owner has brought them up. The CPU scripts
   (`cpu.sh`, `loopback.sh`) are told `--governor any --profile any --no-ac` (power is a label, below) and `--app-cpu LIST`
   (the pinned CPUs are online); `--require-performance` leaves the power checks as written.
2. **The power state is recorded, never changed.** Unless the host is on mains power, in the `performance` profile, with the
   `performance` governor on the run's CPUs (all read from sysfs; unreadable counts as not), every run is `orientation_only` with the
   reasons in `bench.orientation_reasons`, and the runner prints a banner at the start and the end of the sweep. `--require-performance`
   refuses such runs instead.
3. **Pinning.** The budget (`cores`) is a set of CPUs shared by every process of the run, the same for every variant: one hardware
   thread per physical core, the performance cores of a hybrid processor first, the core of CPU 0 last (`--cpus LIST` overrides).
   Every process is started `setpriv --pdeathsig KILL [ip netns exec NS] taskset -c CPUS PROGRAM ...` in its own session; the
   affinity is read back from `/proc` into `bench.placement`. The runner pins itself outside the set when it can.
4. **Processes.** In plan order (responders first, then the shim, requesters, the large transfer), each on a port the runner
   chose free; the next process starts when the port of the one that others call is bound. `mdp_peer` gets
   `latency_histograms=true` and `recovery_histograms=true` from the plan (the library defaults are off) and `--rss-slack`
   only when it was built with a sanitizer. The baselines are started with `--hold`, so the collectors take their last sample of a
   live process; the collectors are those of `tools/collect` (`perf` only when the sweep lists it); a missing one is reported
   unavailable with its reason, never zero.
5. **Drivers.** `calibrate` (one closed-loop run of the same point and variant, cached; its rate is the 100 % an offered load is a
   percentage of), `restart` (the responder is killed and started again on its port, see O-079), `outage` on a network (written,
   needs root, not run), `heterogeneous` (refused). On the loopback the library's `--outage`, `--script` and filter flags do what the
   drivers do on a network.
6. **End.** The run ends when every process has exited (or holds); a process that exits with 2 or more, dies by a signal, writes no
   summary or is still running after duration + the grace (`--grace`, 60 s) fails the run. Every child is killed on any error, on
   SIGINT/SIGTERM (exit 130, the run is `incomplete`) and by the kernel when the runner is killed. The environment `check` is
   run again afterwards (`environment_changed`).
7. **Record.** `run_record.py` builds `run.json` and `series.csv` from the peers' files, with verdicts evaluated by `mdp_peer
   --evaluate`; the fingerprint (kernel, CPU model, governor, power, NIC, build flags, commit, **dirty flag**) is read per run;
   `validate_run.py` checks the result; the `bench` section (docs/run-record.md) is added. A run without its record fails.

## The run folder, resume, flags

`runs/<sweep>/<run-id>/` (`runs/` is git-ignored): `status.json` (running, complete, incomplete, failed, refused), `bench.json`
(the `bench` section), `plan.json`, `commands.txt` (every command line, pinning included), `run.json`, `series.csv`, each process's
output files and log. The id is content-addressed (variant, value, repeat, and a hash of sweep, commit plus the uncommitted
changes of a dirty tree, quick override and `--tag`): running a sweep again skips complete runs and redoes refused, failed and
interrupted ones; `--force` runs all again; `--tag NAME` makes a second invocation of the same tree.

Flags (always recorded in `bench.flags`; a run is `eligible` when no flag of a class its sweep requires, `eligibility.require`,
is set): `verdict_failed` (verdicts), `collector_missing` (collectors), `power_state` (governor), `dirty_tree`,
`git_state_unknown` (clean_tree), `build_not_release`, `build_sanitizer`, `build_unknown`, `placement`, `environment_changed`,
`noisy_neighbour` (the other work on the run's CPUs in the half second before the start is above `--noise-limit`, 20 %; the load
average is recorded for information), `quick_override` (environment), `smoke_override` (smoke). A dirty tree is flagged in the fingerprint
(`fingerprint.git.dirty`) and in the flags.

The original (`result.json`, packets per second, no record) and iperf2 (the pair driver `iperf.py` writes the record) are run too;
the limit: when the runner is killed with SIGKILL during an iperf run the kernel kills `iperf.py` but not the iperf2 programs it
started (SIGINT and SIGTERM kill the whole group).

# Report

`tools/bench/report.py RUNS_DIR --out DIR` turns the raw runs of the runner (`runs/<sweep>/<run-id>/`, git-ignored) into tables and
plots that are committed. The code is `tools/bench/lib/` (`aggregate.py` reads the runs and says what each is worth, `render.py`
the tables, `plots.py` the plots).

```
python3 tools/bench/report.py runs --out results                       # results: only runs that count
python3 tools/bench/report.py runs --out /tmp/res --orientation        # runs taken off the performance host, labelled
python3 tools/bench/report.py runs --out results --check               # nothing written; fails when results/ is not what these runs give
python3 tests/bench/test_report.py                                     # the gate step; fixtures in tests/bench/fixtures/
```

Per sweep, under `--out`: `<sweep>.md` (the page), `<sweep>.csv` (one row per point), `<sweep>.runs.csv` (one row per run folder),
`<sweep>.compare.csv`, `plots/<sweep>.<kind>.plot.json` and `.svg`; `class-<class>.md` (the sweeps of one class), `README.md` (the
index and the rules), `report-files.txt` (what this report wrote: a file of an earlier report that is no longer written is
removed). The first block of every page is the environment fingerprint of the runs in its numbers.

* **A point** is a variant at a value of the varied parameter: median, smallest and largest, quartiles (linear interpolation) and
  the spread by the sweep's own `[spread]` statistic over the repeats that count; the row carries the repeat count, the commit,
  the sweep file, the fingerprint summary and `eligible` (yes only for a result).
* **What counts.** A run is in the numbers when it has no flag and no failed verdict. The sweep's `eligibility.require` decides
  what the runner calls eligible; the report is stricter: a dirty tree, a noisy neighbour, a build that is not release and every
  other flag leave the run out. A run taken off mains power or outside the performance profile (`power_state`) or with `--quick`
  (`quick_override`) is left out too, unless `--orientation` is given: then these two flags are let in, the point says
  `orientation only`, and every page, table and picture that holds such a run says so. The original has no record and is never in a median.
* **Nothing is dropped silently.** A run left out is listed with its reasons on the sweep's page and in `runs.csv`; a run that was
  refused, failed or interrupted is listed with the reason of its status; a run complete in its status whose record is missing,
  unreadable or lacks a field the report reads is listed as damaged on the index and on the sweep's page, written to standard error,
  and makes the exit status 1.
* **Metrics** of a run: throughput is the sum of the load sources' `msgs_per_s` (and `payload_gbytes_per_s`; the background
  `xfer` is not a load source); round-trip percentiles are the worst load source's, absent where no round trip was measured; CPU is the
  user plus system time of every process but `xfer`, per request sent (`reqresp`) or per message sent, and per payload byte the load
  sources sent. The primary metric of a class is `messages_per_s` (`reqresp`, `iops`) or `payload_gbytes_per_s` (`bulk`).
* **Comparison.** Every variant against a reference (`unoptimized`, else `original`, else `tcp_framed`, or `--reference`): the ratio of
  the medians of the primary metric and the spread of each side; a ratio within the noise bound of 1 is printed "within noise". The bound
  is the measured one of `noise.json` (below): the bound of the sweep's class, or the larger bound of a point that the file lists as
  noisier than its class, on either side of the comparison; `--noise FILE` names another file (default: `noise.json` under `--out`),
  `--noise-bound PERCENT` overrides it for every sweep, and without a file the bound is the sweep's own spread limit (the page says
  which). A file that is not valid is a usage error, never a default. Each row of `<sweep>.compare.csv` carries its bound and where it
  came from.
* **Classes.** `reqresp`, `iops` and `bulk` have separate pages, separate primary metrics and separate plots: one plot is one sweep
  and a sweep has one class.
* **Plots**, one set per sweep: `throughput` against the parameter, `latency` (round-trip p50, p99, p99.9 against throughput, points
  labelled by the parameter), `cpu`, and where the parameter is `loss` the throughput kept (percent of the lowest-loss point), where it
  is `rtt` the measured round trip against the one set. A plot is a source (`<sweep>.<kind>.plot.json`: everything the picture draws)
  and a picture (`.svg`, rendered by matplotlib, pinned in `tools/requirements.txt`) whose second line is the comment
  `source: NAME sha256 HASH ; renderer matplotlib VERSION`. The rendering has no date, a fixed id salt and text kept as text. `--check`
  compares the pictures byte for byte; with another matplotlib than the pinned one it fails saying so, and without matplotlib it
  compares each picture's stamp with the hash of its source and says that it could not draw.

The committed example, `tests/bench/fixtures/`, is made up: `make_report_fixtures.py` writes synthetic run folders (a seeded
generator; every record says "not a measurement") with each case on purpose, `results/` beside them is the report of them
(`--orientation`), and both are checked by the generators of the gate.

# Noise bound and ceilings

`tools/bench/noise.py` turns repeated runs into the file the report reads (`results/noise.json`), `tools/bench/ceilings.py` prints the
raw-transport ceilings and the runner's calibrated reference rates of the runs. The method is in the first lines of each program and in
`noise.json` itself.

```
python3 tools/bench/noise.py TAKE_A TAKE_B --confirm TAKE_C --state TEXT --source TEXT --out results/noise.json    # TAKE: a runs folder of one invocation
python3 tools/bench/noise.py TAKE_A TAKE_B --confirm TAKE_C --state TEXT --source TEXT --out results/noise.json --check   # derived again, byte for byte
python3 tools/bench/ceilings.py runs msgsize_iops cores_iops --variants tcp_framed,udp_mmsg,iperf_tcp,iperf_udp   # ceilings, iperf2 included
python3 tools/bench/ceilings.py runs reqresp_offered_load offered_load_iops --calibration                          # the calibrate driver's references
python3 tests/bench/test_noise.py                       # the gate step: known spreads and drifts, the confirming take, the file's refusals
```

The bound of a class is the larger of the 95th percentiles (nearest rank) of its points' spreads (range / median of the repeats of one
take) and of the drifts of their medians between takes, rounded up to a whole percent; a point above it is listed with its own bound;
a confirming take that is not in the bound is held to it. `ceilings.py` reads runs the report leaves out (iperf2's flags) and none with
another flag or a failed verdict.

# Scalability readings

`tools/bench/scaling.py` reads the scalability sweeps' runs (`peers_iops`, `reqresp_incast`, `reqresp_topology`, `topology_iops`, `cores_iops`, `reqresp_cores`): per point the achieved rate, the sources' sharing (jain index),
the CPU per message, the utilization of every thread of every process (collectors' per-thread CPU over the observation) and of the CPU budget, and the first saturated resource (the highest of them at or above 0.85, else "none" with the
highest named); `--state` gives the peer table and confirmation state of the responders. A point is a variant at a value **in one power state**: runs under different profiles are separate rows, never pooled.
`tools/bench/eviction_probe.py` counts what a responder's peer table does when its peers fall silent (a probe, not a measurement; the key is shortened). The method is in the first lines of each program.

```
python3 tools/bench/scaling.py runs reqresp_incast                      # the scaling curve and the first saturated resource per point
python3 tools/bench/scaling.py runs reqresp_incast --state              # peer table and confirmation state
python3 tools/bench/eviction_probe.py --peers 1,8,64                    # evictions after the sources end (about a minute)
python3 tests/bench/test_scaling_tools.py                               # the gate step: synthetic records worked out by hand
```

# Recovery readings

`tools/bench/recovery.py` reads the recovery sweeps' runs (`reqresp_recovery_burst`, `reqresp_outage`, `reqresp_duplication`, `reqresp_reordering`, `reqresp_peer_restart`, `peer_restart_oneway`, `reqresp_hold_message`) from the requester's own series (one sample about every 100 ms):
the baseline rate, the lowest sample over it, the time below half of it, the longest quiet stretch and where it ends, the library's `request_recovery_ms`, and the time a retransmission timer that waits `packet_retransmission_timeout` and doubles says it should take
(a burst of B datagrams with W requests open, an outage of T, a held request of T). Duplication and reordering: the rate against the clean point, what the filter did and what the receiver made of it. A restart run reads the loop after the responder was started
again (back at a tenth of its baseline rate or "not within the run") and the requests the restart ended; such a run fails some verdicts by construction and is read with them listed. A point is a variant at a value **in one power state**, as in `scaling.py`.
The burst of `burst_drop` starts at the 100000th data datagram of the requester (`BURST_AT` in `plan.py`: a few seconds in at 30 thousand requests per second, after the warm-up). The held request of `hold` is the first request that begins
one second after the warm-up (`tools/udp_shim.py --hold-after S --hold-for T`; the hold reads the library's wire format, the shim's trace and strip options the original's).

```
python3 tools/bench/recovery.py runs reqresp_recovery_burst reqresp_outage       # stall, recovery and the timer's expectation per point
python3 tools/bench/recovery.py runs reqresp_duplication reqresp_reordering      # rate against the clean point, duplicates absorbed
python3 tools/bench/recovery.py runs reqresp_peer_restart peer_restart_oneway    # the loop after the responder is started again
python3 tests/bench/test_recovery_tools.py                                       # the gate step: series and records worked out by hand
```

# Validation of the harness

Known-answer checks that the harness measures what it claims, in `tools/bench/validate/` (the report with the commands and their
output: `plans/m0-poc/p3-bench-infra/harness-validation.md`). They run by name, never in the gate: they read the clock.

```
python3 tools/bench/validate/validate.py calibrate   # a responder of known cost (tcp_framed --work-ns): the cost per request is recovered, the CPU equals /proc
python3 tools/bench/validate/validate.py loss        # library filter and udp_shim at 1, 5 and 20 % read back within a binomial bound; the shim's drops replay from its seed
python3 tools/bench/validate/validate.py placement   # Cpus_allowed_list and the CPUs the threads ran on, from /proc, are the sweep's budget; runs that cannot be placed are refused
python3 tools/bench/validate/validate.py warmup      # removing the warm-up changes the number only for a source with a ramp
python3 tools/bench/validate/validate.py repro       # two invocations of an iops sweep and of a loss row agree within the sweep's spread; the noise floor
python3 tools/bench/validate/validate.py netem        # the root-only netem read-back: its dry run
python3 tools/bench/validate/netem_readback.py --dry-run   # the commands the owner runs as root (needs tools/env/netns.sh up); no --dry-run: runs them
python3 tests/bench/test_validate.py                  # the deterministic part: the gate step
```

`--work-ns N` (and `--work-initial-ns N --work-initial-for T`, a ramp) of `tcp_framed` and `udp_mmsg`: a responder spends N ns of its
thread's CPU clock on every request before it answers, and records how many requests it worked on and what the clock says it spent
(`work_*` in `library_config`). The harness has no sweep parameter for it: the checks put a generated `tcp_framed` that adds the
flag to the responder where the runner looks for the programs (`run.py --bench-dir`). `Watch` (`tools/bench/validate/vlib.py`) reads
`/proc` of the processes of a run by itself, apart from the runner and the collectors. Every number of a check is labelled
`ORIENTATION ONLY` unless the host is on mains power in the `performance` platform profile with the `performance` governor, as the runner reads it.
