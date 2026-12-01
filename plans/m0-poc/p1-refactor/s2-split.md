# P1-S2 — Split `src/mdp/mdp.cc`

**Goal.** Logical components in separate translation units; **behaviour
unchanged** (pure move plus the minimum for linking).

## Target units (O-008 default layout)

| Unit | Content (from original) |
| --- | --- |
| `wire.h/.cc` | `mdp_msg_header`, flags and id macros turned into constexpr/inline, confirmation structs, (de)serialization helpers |
| `config.h/.cc` | timings (`heartbeat_period`, `heartbeat_timeout`), `MTU_SIZE`, `MAX_MSG`, batch sizes, buffer size — as a struct with the original values as defaults |
| `stats.h/.cc` | `stats_t` |
| `peer.h/.cc` | `mdp_peer`, peer table, `mdp_confirmation`, pending-confirmation bookkeeping |
| `receiver.cc` | `receiver_state`, `recvmmsg` loop, packet dispatch (`handle_*`) |
| `sender.cc` | `sender_state`, packet preparation, `sendmmsg` loop, load generator (still here; moves in S5) |
| `mdp.cc` | start/stop, glue, `to_string`, `mdp_print_state` |

Header stays `include/mdp.h`; private headers under `src/mdp/`.

## Rules

- Move first, no edits inside bodies except includes and `static`→internal
  linkage; formatting by `clang-format`.
- No container, lock, constant or ordering change (Q-002).
- Do not fix F-001…F-010 here.

## Exit criteria (invariance)

- Original and refactored `mdp_peer` run the same scripted loopback scenario
  (fixed message count via a temporary `number_of_load_messages` env override
  kept only in the test harness, not the product): final counters of sent,
  received, confirmed, `ccmid`/`pccmid` agree; received payload bytes hash
  identically on both sides (tapped by a `recvmsg` shim, no product change).
- Packet-capture comparison of the *set* of message ids and flags on the wire
  (order and timing are not compared).
- `./run_tests.sh` passes; build produces no new warnings.

## Sweeps after the last edit

Invariance run ×3 (to expose timing-dependent disagreement), sanitizer builds.
