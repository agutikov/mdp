# P4a — Code review and refactor

**Goal.** Before anything is optimized, the implementation is read at the level of the code and brought in line
with the C++ Core Guidelines and current practice: dead code gone, ownership and lifetimes explicit, interfaces
narrow, the same checks run by the gate afterwards so it stays that way. Owner's ruling R-26(c): "the
implementation is already in a good shape, but before moving to optimization let's review the C++ code from the
code level perspective (like unused CONFIRMATION_BATCH_SIZE) ... according to core quidelines and best practices
for C++".

Runs after P4 (the baseline is measured on the unreviewed build and stays the reference) and before P5. It is a
refactor: **behaviour and speed do not change** (Q-001, Q-002 in spirit). A review finding that is a wrong
answer is filed first (register row and witness) and fixed in its own commit, never inside a refactor commit.

## Stages

| Stage | Brief | Output |
| --- | --- | --- |
| [S1 Architecture diagrams](s1-architecture-diagrams.md) | The current implementation drawn (Q-015): threads, loops, queues, maps, sockets, locks; plus first sketches of split architectures for the P5 design. | `docs/architecture/`, sketches under P5 |
| [S2 Review tooling](s2-review-tooling.md) | Which checks run (compiler warnings, `clang-tidy` Core Guidelines set, `cppcheck`, an unused-symbol check) and how they join the gate, with every disabled rule explained. | Configuration, baseline report of findings |
| [S3 Review](s3-review.md) | Module by module, reading plus the tools' output: a list of items, each classed mechanical, API-touching, behaviour-touching or wrong answer. | [`review.md`](review.md), findings filed |
| [S4 Refactor](s4-refactor.md) | The mechanical items, in commits of one kind each, every one proven by invariance; `protocol.h` removed (R-26(a), O-106). | Refactored tree |
| [S5 Configurable sizes](s5-configurable-sizes.md) | R-28: every size, count, capacity and bound that is not fixed by the wire format becomes a configuration key (defaults unchanged, ranges validated, memory cost stated); a gate step fails on a new hardcoded size. | Keys, `sizes.md`, `tools/check_sizes.py` |
| [S6 Close](s6-close.md) | Gate, heavy suite, mutation, sanitizers; neutrality against the P4 reference build; the new starting build id for P5. | Report, STATUS |

## Rules

- Product text stays in release voice; comments say what the code is, not what it was.
- A refactor commit does one kind of change (renames, `const`, ownership, dead code, include hygiene, ...) and the
  suite is green on it; the full gate runs per batch, on the last commit.
- Public headers (`include/mdp/`) change only for items the owner has seen: the API-touching items go to the
  ledger with the proposed diff, the default is "leave"; an accepted API change is its own commit and
  updates docs, schemas and `examples/`. S5's new configuration keys are accepted by R-28.
- Every deviation from a Core Guidelines rule that a check reports is either fixed or suppressed **where it
  happens** with the rule id and the reason; a whole check is disabled only with a comment in the configuration.
- A claim that something is unused is a check's output (compiler, tidy, cppcheck, the unused-symbol script), not
  a reading ("an absence by naming the check", CLAUDE.md).

## Exit criteria

1. `./run_tests.sh` green with the new checks inside it (a check that cannot run on a host says so and counts as
   skipped, as the format step does), heavy suite, mutation build, ASan/UBSan and TSan.
2. No unused symbol in `include/ src/` (the check fails on one); `src/mdp/protocol.h` gone.
3. The review list is closed: each item done, parked with a ledger row (API- or behaviour-touching), or rejected
   with a reason; wrong answers are in the register.
4. The P4-reference build and the final build (default configuration) give the same delivered sets on the invariance scenarios and the
   same numbers inside the noise bound on the primary-workload sweeps (O-105).
5. The architecture diagrams of the current state are in `docs/` and checked by a generator.
6. No hardcoded size outside the listed wire constants: `tools/check_sizes.py --check` is a gate step (R-28, S5).
