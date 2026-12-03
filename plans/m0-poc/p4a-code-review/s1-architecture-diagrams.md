# P4a-S1 — Architecture diagrams of the current state

**Goal.** One picture a new reader can use to find where a datagram goes and which thread touches what; and the
sketches the thread-decomposition design (P5) starts from. Tool: Graphviz `dot`, PlantUML for sequences
([Q-015](../../decisions/Q-015-diagram-tooling.md)).

## Work

1. **Read the code, draw what it does**, not what the notes say: for each context, the threads (names as in the
   code: sender, receiver, timer/heartbeat, application threads, the asio part if any), each loop with what it waits
   on and its period or budget, sockets and the system calls on them (`sendmmsg`, `recvmmsg`, batch sizes), every
   queue and buffer (send slots, receive slots, application receive queue, event queue, reassembly buffers) with
   its owner, bound and which threads push and pop, the maps and sets (peer table, per-peer windows, deadline
   sets, confirmed/awaiting maps), and every mutex and condition variable with what it guards.
2. Pages under `docs/architecture/` (a row in `docs/README.md`, implementation perspective): `threads.dot` (who runs
   what), `datapath.dot` (a datagram's way in and out: socket to application and back, with the copies), `state.dot`
   (per-peer state: windows, timers, counters), and one PlantUML sequence for a message and its confirmation. Each
   picture has a short text that says what to read in it and names the source files and functions; the claims in
   the text are the ones the code supports (a name that moves breaks the page: `--check` finds it, see 3).
3. **Generator** `tools/gen_diagrams.py` renders every `*.dot` / `*.puml` under `docs/` to SVG next to its source with
   the hash stamp (Q-015); `--check` fails on a stale stamp, a missing rendering, and on a function or file
   name in a page's "where in the code" list that no longer exists in `src/`. Listed in `tools/generators.list`.
4. **Sketches of the split** (plans, not docs): under `plans/m0-poc/p5-optimizations/decomposition/`, the
   current layout once more as the reference and three or four variants as `dot` files: (a) receive thread plus
   handler worker(s) with a queue of datagram batches between; (b) the sender cut into scheduler and
   transmitter; (c) several receivers on one port (`SO_REUSEPORT`) or several instances on different ports;
   (d) a timer/heartbeat thread of its own. Each sketch shows threads, queues, the maps each thread would
   touch and the locks that would be needed. They are inputs: the design stage ([P5-S5](../p5-optimizations/s5-decomposition-design.md))
   decides, and may redraw them.

## Files in scope

`docs/architecture/`, `docs/README.md`, `tools/gen_diagrams.py`, `tools/generators.list`, `plans/`.

## Exit criteria

- The pictures of the current state are in `docs/`, rendered and stamped; the generator `--check` is green and
  fails on a seeded stale rendering and on a seeded dead function name (tests).
- Every thread, loop, queue, mutex, socket and map of `src/mdp/` appears at least once (a checklist built from
  the source in the page, produced by the generator from a list of names that is itself checked against
  the source, so a new mutex that is not in the picture fails the check).
- Sketches exist for the P5 design stage.

## Sweeps after the last edit

Docs-only: `tools/release_voice.sh` and the generators' `--check`; no gate.
