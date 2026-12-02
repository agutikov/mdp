# P1a-A1 — `mdp_peer` binds 0.0.0.0 and picks a port

**Goal.** R-14: `mdp_peer` with no `--listen` binds `0.0.0.0` on the first free
UDP port starting from 9000 and prints the chosen endpoint (stdout line and in
the JSON summary) so scripts can read it.

## Work

- `--listen` becomes optional: `HOST:PORT`, `:PORT`, `HOST` (port auto), absent
  (0.0.0.0, auto). Auto-select: try 9000, 9001, … until `bind` succeeds (bounded
  retries, clear error at the end); report the endpoint actually bound.
- A wildcard-bound peer needs a source address for peers to reply to: state in
  docs/peer.md how the endpoint is advertised (a peer is addressed by the source
  address the other side sees; behaviour of 0.0.0.0 versus a specific interface
  is documented, and tested on loopback with two peers where only one side is
  told the other's port).
- `--dest` accepts `HOST:PORT`, `PORT` (localhost) for quick local runs.
- Tests: two peers started with no arguments in sequence get ports 9000 and 9001
  (when free) and reach each other; port-in-use is skipped; all ports taken in a
  small test range gives the clear error. Tests must not assume 9000 is free: the
  start of the search range is a documented, overridable option (`--port-base`).

## Exit criteria

Gate green; `docs/peer.md` and README quick start use the no-argument form.

## Result

- `--listen` is optional: `HOST:PORT`, `:PORT`, `HOST` (port searched), absent
  (0.0.0.0, searched). The search tries `--port-base` (default 9000) and
  `--port-tries` (default 100) consecutive ports, skips `EADDRINUSE`, and ends
  with "no free UDP port ..." (exit 2). The endpoint bound is the first stdout
  line and the summary's `listen`.
- `--dest` also takes a bare `PORT` (127.0.0.1).
- Wildcard addressing documented in `docs/peer.md` (Endpoint): replies go to the
  source address seen. Scenario `auto_port` in `tests/peer/run_peer_tests.py`:
  two no-argument peers on consecutive ports from a free base, only the sender
  told the port, busy port skipped, HOST and :PORT forms, range exhausted;
  `command_line` gained two refusals. Tests use a base found free at run time.
- docs/peer.md and the README quick start use the no-argument form.
- Deviation: an explicit port (including 0) is never searched; only an absent
  port is. `--port-tries` is an added option so the exhaustion test needs a
  small range.
