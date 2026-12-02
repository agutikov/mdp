# Q-011 — Release is the default build type

**Decision.** The owner's ruling for O-034: "build release by default".
`meson.build` sets `buildtype=release` in `default_options` (it was `debug`),
so `meson setup build` gives an optimized build (`-O3`, no debug info).

- The gate's sanitizer builds (`build/asan`, `build/tsan`) are set to `debug`
  explicitly in `run_tests.sh`: their reports need symbols and every frame.
- A build directory configured earlier keeps its build type (Meson does not
  change it); `meson configure build -Dbuildtype=release` switches it.
- Benchmarks still take their binaries from `tools/bench_build.sh`
  (`BUILDTYPE`, default release, directory `build/bench-*`), so a benchmark
  never depends on how `build/` was configured; the original's benchmark build
  is `BUILDTYPE=release tools/build_original.sh`. The witnesses keep building
  the tag at its own default (debug), as before.

**Why.** P1a-A2: the debug build was 8 times slower than release (the
original barely noticed), which made the owner's first comparison read 40
times instead of 2.8 ([throughput-gap.md](../m0-poc/open_questions/throughput-gap.md)).

**Applies to.** `meson.build`, `run_tests.sh`, every number taken from `build/`.
