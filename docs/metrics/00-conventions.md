# Conventions

What every page of the catalogue assumes: where a number comes from, the window rates are taken over, the clock, the notation, and what the status of a metric means.

A metric is defined once, on one page, in the same form: a definition with a formula, its unit, where it is measured, which counters or fields it is made from (`Names`), its status, what collecting it costs and the invariant check that fails when the definition is violated. The index of all metrics, generated from the pages, is [README.md](README.md).

## Where a number comes from

| Source | What it is | Reaches the user as |
| --- | --- | --- |
| library | counters and gauges of an instance and of each peer ([statistics.md](../statistics.md)) | `stats_snapshot()`, JSON, CSV time series |
| peer | what `mdp_peer` measures on top of the library: verification, latencies, CPU, rates over the window ([peer.md](../peer.md)) | summary fields ([peer-summary.md](../peer-summary.md)) |
| external | what the library cannot see: kernel socket drops, context switches, resident memory, hardware counters | the collectors (below) |

A counter only grows; a gauge is the amount of state that exists now. One snapshot of a running instance is not one instant; after `stop()` the identities between counters are exact.

## Window

A rate is a count over a window of $T$ seconds. The window ends with the end of generation (a run limited by duration), with the last completion (a run limited by count) or with the last verified message (a receiver); a warm-up at the start is left out. The summary names the window it used (`window_basis`, `window_s`). A rate is never quoted without its window; a count over the whole run is not a rate over the window.

## Clock

Every time in the catalogue is a difference of two readings of `steady_clock` (monotonic: a step of the wall clock does not change it). The readings of two processes are comparable only on one host, so a time that needs both ends' clocks is defined for a same-host run only (one-way time); across hosts only times measured with one clock are reported (confirmation time, round trip time).

## Notation

$N_x$ is the count of $x$ over the window, $T$ the window length, $H = 20$ the bytes of a datagram header (`datagram_header_size`). Payload bytes are the bytes of the application's messages. Datagram bytes are whole datagrams, header included. Sums over the instances of a run are written $\sum$.

## Status

- **available**: the library or the peer exports everything the definition needs.
- **partly**: the definition is complete, a part of it is exported; `Missing` says which.
- **not available**: the definition is complete and nothing is exported. A figure that could not be collected is reported as unavailable, never as 0.

## Collectors

External figures are collected by small tools in `tools/collect` that read `/proc` and run unprivileged programs only (`ss`, `tc`, `ethtool`; `perf stat` where the host permits it). They never change a setting: the governor, the platform profile and `kernel.perf_event_paranoid` are read, and when a figure needs a different value the collector says so with the command for the owner to run. `tools/collect/run_collected.py MDP_PEER` runs a sender and a receiver of `mdp_peer` on loopback with the collectors attached and writes the run record, `run.json` and `series.csv` ([run-record.md](../run-record.md): the fingerprint, and for each peer its summary, its collectors' document and its verdicts); `tools/collect/fingerprint.py` records the environment (kernel, CPU, SMT, governor, turbo, power source and profile, sysctls, interfaces, build, git commit and dirty flag) and labels it *orientation only* unless the host is on mains power in the `performance` profile.

A figure is either a number or `{"available": false, "reason": "..."}`: a missing tool, a missing permission, a vanished process and a counter the kernel does not have are reported as unavailable with the reason, and a figure derived from one is unavailable too, never 0. The unit and meaning of every key of the collectors' document and of the fingerprint are in `tools/collect/fields.py` and in the tables of [run-record.md](../run-record.md) generated from it; a test fails on a key that is not listed, and `tools/validate_run.py` fails a record with a key that is not.

## Invariant checks

Every metric names the checks that hold it (`Check`). They are in `tests/metrics/`; the generated index lists what each one holds. A check applies to a run when the run carries what it needs; a check of a metric that is not exported yet is a function of numbers, tried on an example that satisfies the definition and one that violates it.

## The request/response workload

The headline metrics are those of 4 KiB requests, many open at once, each answered by the peer: completed requests per second, round trip time at p50, p99 and p99.9, CPU per request at both ends, the retransmitted share, receiver socket drops, and the recovery time of a request after a burst of loss. They are marked *headline* in the index.
