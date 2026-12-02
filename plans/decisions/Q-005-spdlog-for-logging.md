# Q-005 — Logging uses spdlog; no hand-made logger

**Decision.** The library logs through spdlog (system package, found with
`dependency('spdlog')`; a build without it fails with an install hint). The
hand-made logger from P1-S4 (`src/mdp/logger.*`, the level/sink/format code) is
removed. Levels, sinks and line format are spdlog's (`trace…critical`, `off`).
Each instance owns a named `spdlog::logger` (name = local endpoint) created with a
default stderr sink unless the application passes its own
`std::shared_ptr<spdlog::logger>` (or sinks) in the configuration. `trace` is
compiled out by `SPDLOG_ACTIVE_LEVEL` set from the existing meson option, so the
hot-path cost rule of S4 holds. No global spdlog default logger is touched.

**Why.** Owner ruling R-12 in [../rulings.md](../rulings.md). Less code to own,
tested sinks and formatting, usable from the application's own logging setup.

**Consequences.** spdlog/fmt become a public dependency of the headers that
expose the logger in configuration; documented in the README. Counters and
JSON/CSV statistics (P1-S4) are unaffected: they are not logging.
