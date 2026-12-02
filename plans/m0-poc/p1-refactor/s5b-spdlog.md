# P1-S5b — Logging through spdlog

**Goal.** Delete the logger written in S4 and use spdlog instead
([Q-005](../../decisions/Q-005-spdlog-for-logging.md), R-12). Counters, gauges,
JSON/CSV output and the generated schema are not touched.

## Work

1. Meson: `dependency('spdlog')` (and fmt through it) for the library; clear
   `error()` with an install hint when missing; document in `README.md`.
2. Remove `src/mdp/logger.*` and the custom level enum, sink, line-format and
   file-open code. Library call sites use the instance's `spdlog::logger`
   (`SPDLOG_LOGGER_TRACE/DEBUG/INFO/WARN/ERROR` macros so that compile-time
   level removal works).
3. Configuration: `config::log` shrinks to `{ level, std::shared_ptr<spdlog::logger> logger }`
   (null logger → the instance creates `spdlog::stderr_color_mt`-style logger
   named by its local endpoint, **not** registered globally, so two instances
   never clash). The application may share or replace sinks freely. Level
   strings in `config::from_string` map to spdlog levels (`off|error|warn|info|debug|trace`
   kept as accepted spellings, plus spdlog's own).
4. `-Dmdp_trace=true` sets `SPDLOG_ACTIVE_LEVEL=SPDLOG_LEVEL_TRACE` for the
   library; otherwise the active level is `DEBUG`, so trace call sites cost
   nothing. `mdp::trace_compiled()` keeps its meaning.
5. `mdp_peer`: `MDP_LOG_LEVEL` kept; its own output stays printf/printed from
   the snapshot (it is an application, not the library).
6. Tests: logging test rewritten against spdlog (a capturing sink checks level
   filtering, message arrival per instance, two instances with distinct
   logger names, trace present/absent in the two builds); `check_no_stdio.sh`
   stays; sanitizers (TSan: two instances logging concurrently).
7. Docs: `docs/` and `README.md` describe the spdlog-based configuration
   (current state only).

## Exit criteria

- No custom logging code remains (`grep` gate: no level enum / sink class under
  `src/mdp/`; the existing no-stdio check still passes).
- Behavioural invariance: invariance harness and stats tests unchanged and
  green; log lines for the same scripted sequence appear at the same levels as
  before (list compared in the test, text format is spdlog's and may differ).
- `./run_tests.sh` green including the `mdp_trace=true` build and sanitizers.

## Sweeps after the last edit

Gate; invariance harness; TSan two-instance logging test.
