# P3-S4 — Runner

**Goal.** One command runs a sweep end to end with environment checks, pinning, collectors, warm-up, drain and verdicts; a run without its fingerprint and verdicts is not a result.

## Work

1. `tools/bench/run.py <sweep>`: bring up peers with `taskset`/`--cpu-*` pinning, start collectors (P2-S4), warm up, measure, drain, tear down; refuses to start when `env check` fails or the governor does not match; kills children on any error.
2. `runs/<sweep>/<run-id>/` git-ignored: raw outputs, `run.json`, `series.csv`, collector logs, fingerprint, verdicts; run ids content-addressed by (sweep, variant, value, repeat, commit).
3. Eligibility flags set automatically: verdict failed, collector missing, governor wrong, dirty tree, build type not release, unexpected netem state, noisy neighbour (load average over threshold at start).
4. Resumable: re-running skips complete runs; interrupted runs are marked incomplete.
5. Dry-run mode prints commands; `--only variant=…` for debugging.

## Files in scope

`tools/bench/run.py`, `tools/bench/lib/`, `tests/bench/`.

## Exit criteria

- A loopback sweep (message size, 3 repeats) runs twice and agrees within the sweep's declared spread; a deliberately broken peer produces an ineligible run; killing the runner leaves no stray processes.

## Sweeps after the last edit

Gate (unit tests of planner/eligibility with fake peers); the loopback sweep twice (outputs pasted).

## State

**Done.** `tools/bench/run.py` and `tools/bench/lib/`, described in [tools/bench/README.md](../../../tools/bench/README.md)
("Runner"); the `bench` section of the run record (`docs/run-record.md`, schema version 2); defaults O-075..O-081; evidence in the
[phase README](README.md). Held by `meson test -C build bench_runner` (`tests/bench/test_runner.py`, with the stand-in peer
`tests/bench/fake_peer.py`: order, pinning, refusals, power state, dirty flag, cleanup, resume, quick override, the spread
statistics; and a tiny loopback run of `mdp_peer`, `tcp_framed` and `udp_mmsg` whose records validate, and of a corrupting peer
whose run is flagged and ineligible), no timing assertion.

- The brief's "refuses when the governor does not match" is a label by default (O-075): this host runs on `balanced` and
  `powersave`, so every number it takes is orientation only; `--require-performance` refuses instead.
- Not run, only written: the `outage` driver on a network (it drives `netem.sh`, needs root) and everything in a namespace
  (O-067). `heterogeneous` is refused: `tools/env` builds one pair of namespaces, not a path per peer.
- Found on the way: a restarted responder never sees the end of its sources and a requester whose responder was killed does
  not complete its drain (the run ends at the drain timeout); the runner stops the restarted process with SIGTERM and the
  run fails `unique_delivery`, `loss_accounting` and `eventual_completion` by construction (O-079). Whether P4 judges restart rows
  by other rules is the owner's.
- Left for S5: aggregation over the repeats (median, spread, flagged runs) and the reports; `run.py --compare` is only the
  comparison of two invocations that the exit criterion asks for.
