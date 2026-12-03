# P4a-S4 — Refactor

**Goal.** The mechanical items of the review are done, in small commits, each proven not to change the answer.

## Work

1. **Order**: items grouped by kind (dead code first: it shrinks what follows; then constants and `protocol.h`; names;
   `const`/`constexpr`/`noexcept`/`[[nodiscard]]`; ownership and smart pointers; spans and arrays instead of pointer
   plus length; casts and conversions; include hygiene; duplicated code; comments). One kind per commit (or a few
   commits of one kind), the commit message lists the item ids (`CR-n`).
2. **`protocol.h`** (R-26(a), O-106): the file and `CONFIRMATION_BATCH_SIZE` are removed; the receiver's slot count
   (`MAX_MSG`) becomes a named constant of the receiver (the same value 1024, comment says what it is: datagram
   slots per `recvmmsg` call), `sender.h` and `peer.h` stop including what they do not use. The value stays: raising
   it changes memory and batching and is measured in P5. S5 then turns it into a configuration key (R-28).
3. **Proof per commit**: the unit and integration tests, the oracle and invariance scenarios (`tools/invariance/`:
   original-vs-current style, shuffled/duplicated/dropped packets, instance count, configuration); for a
   commit that touches a lock, an atomic or a thread boundary the TSan build; the sanitizers on the batch's last
   commit. `git diff` of the generated output files (`docs/` generators `--check`) shows no change unless the item
   says so.
4. **Speed**: nothing that could change the generated machine code materially goes in unmeasured. Items that
   might (inlining, a copy that becomes a move, a `shared_ptr` that becomes a `unique_ptr`) are listed
   and checked together by S6; if one costs speed it is reverted and parked as a P5 candidate, not kept.
5. The checks that were not yet clean at S2 are made clean and join the gate.
6. API-touching items accepted by the owner (ledger) are done last, each in its own commit with docs, schemas
   and examples.

## Files in scope

`src/`, `include/` (accepted items only), `tests/`, `tools/`, `docs/` (generated pages follow), `plans/`.

## Exit criteria

- Every mechanical item is done or rejected with a reason in `review.md`; every commit is green on the suite;
  `src/mdp/protocol.h` does not exist; the unused-symbol check and the Core Guidelines checks are gate steps and green.

## Sweeps after the last edit

Full gate, heavy suite, mutation build.
