# P4a-S3 — Review

**Goal.** Everything in `include/` and `src/` has been read by a reviewer with the tool output next to it, and
each observation is an item with a class and an owner decision where one is needed.

## Work

1. Read module by module in dependency order: `buffer`, `wire`, `config`, `timing`, `blocks`, `stat_counters`, `mtu`,
   `filter`, `sender_window`, `receiver_window`, `peer`, `sender`, `receiver`, `messaging`, `context`,
   `instance`, then `src/peer/` and the public headers. Per module the questions of the Core Guidelines groups: interfaces
   (I), functions (F), classes (C), resource management and ownership (R), expressions and statements (ES),
   concurrency (CP), error handling (E), constants and immutability (Con), naming and comments (NL), source files (SF).
2. Item format in `plans/m0-poc/p4a-code-review/review.md`: id (`CR-n`), place (`path:line`), the rule (Core Guidelines
   id or the tool's check name), what is wrong or unclear, the proposed change, the class:
   - **mechanical**: no observable effect (dead code, `const`, `[[nodiscard]]`, `noexcept` where already true,
     include hygiene, naming, `std::span`/`std::array` for pointer+length, `enum class`, narrowing casts made explicit,
     magic numbers named, comment that is out of date, duplicated code folded);
   - **API-touching**: a public header changes (ledger row with the diff, default "leave");
   - **behaviour-touching**: could change what is delivered, when, or how fast (parked: ledger row or
     `open_questions/`, not done here);
   - **wrong answer**: a defect (register row and witness first, own fix commit, regression test).
3. Specific points to look at because the owner named them or the plans did: `protocol.h` and its two constants
   (R-26(a), O-106: `CONFIRMATION_BATCH_SIZE` is referenced nowhere; `MAX_MSG` is the receiver's `recvmmsg` slot
   count), other constants that are defined and unused or defined far from their only user, `shared_ptr` where
   a `unique_ptr` or a value does, raw `new`/`delete`/`malloc`, C arrays and C casts, `memcpy` of non-trivial
   types, signed/unsigned mixes, lock scopes and lock order (the per-peer mutex, `rx_mutex`, `event_mutex`),
   `std::atomic` memory orders (default `seq_cst` everywhere or reasoned?), condition-variable predicates,
   exceptions across the thread boundary, two threads reading a plain field, destructor order and joins.
4. Each item is checked against the tools: "unused" and "unreachable" claims name the check.

## Files in scope

`plans/m0-poc/p4a-code-review/review.md`, findings, ledger (read-only on the source).

## Exit criteria

- Every file of `include/` and `src/` is listed as read; every item has its class; the counts by class and rule are
  in the page; wrong answers are in the register with witnesses; the API- and behaviour-touching items are ledger rows.

## Sweeps after the last edit

None (reading); release voice for the plan files.
