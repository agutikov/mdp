# P5-S11 — Slot: build flags and allocators as rows

**Goal.** What the compiler and the allocator give without a line of source changing, reported as separate rows so
that nobody mistakes it for an implementation improvement.

## Work

1. `-O2` against `-O3`, LTO, `-march=native` (reported with the CPU named: it is not portable), each alone and
   cumulative, on the release build; the default build type stays what Q-011 decided unless the owner rules.
2. Allocators by `LD_PRELOAD` (S7 may already have taken them: not repeated).
3. A flag that wins is a proposal to the owner (it changes how the library is built for everyone); `-march=native`
   never becomes a default.

## Files in scope

`meson.build` options (off by default), `tools/bench_build.sh`, `plans/`, `results/p5/`.

## Exit criteria

Table of rows with spread against the bound; build ids; a recommendation per row (adopt, report only, reject).

## Sweeps after the last edit

The affected sweeps; the gate if `meson.build` changed.
