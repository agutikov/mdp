# P4-S8 — Profiling

**Goal.** Evidence for every bottleneck candidate; one page per bottleneck.

## Work

1. For each configuration where S3–S7 show a limit: `perf record -g` flame graphs (sender thread, receiver thread, app thread), `perf stat` counters, allocation counts, lock contention (`perf lock`/mutex wait via eBPF only if the owner enables it), syscall counts/batch fill, cache-miss rates.
2. Rank bottlenecks by recoverable share with the evidence link; classify: protocol-inherent / implementation / configuration.
3. Feeds P5 (candidates selected from this list only).

## Files in scope

profiles under `results/profiles/` (flame graphs as svg with source hash), `p4-baseline/bottlenecks.md`.

## Exit criteria

- Ranked list; each entry has a reproducible command and its output.

## Sweeps after the last edit

Profiles re-taken after the last code edit (none expected in P4).
