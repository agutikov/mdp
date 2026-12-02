# P1-S3 — Encapsulate global state in an instance

**Goal.** No mutable namespace-scope state; one `mdp::context` object owns
socket, threads, peer table, statistics and configuration. Still two threads,
still `recvmmsg`/`sendmmsg` ([Q-001](../../decisions/Q-001-preserve-design.md)).

## Work

- `class context` (header-visible interface minimal; internals in `src/mdp/`):
  constructed from a `config`, owns `asio::io_context` (used for address
  resolution and the socket handle only, as today), the UDP socket, receiver and
  sender state, `peer_table` (map by endpoint under a mutex, as today),
  statistics, the two threads.
- `start()` / `stop()` with join; destructor stops. `stop()` is immediate in this
  stage; graceful drain arrives with S6.
- Replace `exit()` calls in library code by error returns / exceptions carried to
  the owner of the instance (`F-005`/`F-007` behaviours stay; only the exit
  mechanism changes, and a test shows the instance reports it).
- Multiple instances per process, each with its own port (former `TODO.md` item).
- `include/mdp.h` becomes `include/mdp/context.h` (+ `config.h`); old free
  functions removed (no compatibility, R-11/Q-004).
- Lint: `tools/check_no_globals.sh` fails on non-const, non-`thread_local`
  namespace-scope or function-`static` variables in `src/mdp/` (via `nm` of
  object files, `.bss`/`.data` symbols from the library objects).

## Exit criteria

- Gate lint passes; two `context` objects in one process exchange unreliable
  packets on loopback (the pre-S6 behaviour) in an integration test.
- Invariance: results of the S2 scenario unchanged with 1 and with 2
  instances present in the process (second one idle).
- Sanitizers clean, including start/stop ×1000 without leaks (ASan leak check)
  and thread-sanitizer run of a 2-instance test.

## Sweeps after the last edit

S2 invariance scenario; start/stop soak; `./run_tests.sh`.
