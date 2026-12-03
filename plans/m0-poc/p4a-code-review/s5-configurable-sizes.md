# P4a-S5 — Configurable sizes

**Goal.** Owner's ruling R-28: "add stage that makes all possible sizes (like MAX_MSG) configurable, not
hardcoded". After this stage no size, count, capacity or bound that a deployment might want different is a
number in the code: it is a configuration key with a documented default, a validated range and a stated memory
cost, or it is a named protocol constant (the wire format fixes it) listed with its reason. A gate step keeps it
so. Defaults equal today's values: **behaviour and speed with the default configuration do not change**.

## Work

0. **Inventory and design first** (CLAUDE.md "Design before building"), page `plans/m0-poc/p4a-code-review/sizes.md`,
   written before any code change. The inventory is the output of a script over `include/mdp/` and `src/mdp/`
   (integer literals and integral `constexpr`/`static constexpr` values; `tools/check_sizes.py --list`), not a
   reading. Every entry is classed:
   - **wire**: fixed by the datagram format (header and entry sizes, flag bits, id and incarnation bit widths, the
     checksum polynomial and tables, the largest id): stays a named constant in `wire.h`; listed with the reason.
   - **already a key**: the `max_*` keys, `block_size`, socket buffers, `retransmission_*`: unchanged, checked that
     the default in the code is written once (key default, not repeated in `sender_window.h` or `receiver_window.h`
     defaults that a key overrides).
   - **hardcoded tunable**: a size, count, capacity or bound that is neither. Known at the time of writing (the
     script is authoritative, not this list): the receiver's datagram slots per `recvmmsg` call (`MAX_MSG`,
     1024, R-26(a)); the sender's `messages_capacity` (1024); the receiver's held-datagram cap (`max_held`,
     100'000); the default reassembly budget (64 MiB, 1024 messages) in `receiver_window.cc`; the 4096-byte
     floor in `context.cc`; the per-peer datagram bound per round (32, O-029); `backoff_cap_exponent`;
     any array sized by one of these.
   - **time**: a delay, period or sleep (the 1 ms loop sleep, F-008): listed, not made configurable here (the
     ruling says sizes; changing what a timer does is a P5 question); a ledger row names them and the default is
     "leave".
   For each hardcoded tunable the page gives: the key name (in the style of the existing keys), default (today's
   value), valid range and the error text on a violation, what memory it costs as a TeX formula
   (e.g. receive slots $\times$ the datagram buffer, 64 k slots about 96 MiB per context), which thread owns it,
   and whether it can change while running (no: fixed at construction, so no allocation on the hot path).
   A worked example per key: the configuration, the numbers it gives, the log line or error it produces.
1. **Keys.** `include/mdp/config.h`, `src/mdp/config.cc` (parsing, validation, text form), the places that used the
   constants. Fixed-size arrays that depended on a constant become one allocation at construction (sized once,
   never resized on the hot path). The accepted API change is its own commit and updates, in the same commit,
   the generated pages (`docs/config-keys.md`, `docs/stats-schema.json` if configuration is echoed there, the
   peer's flags and `docs/peer.md`), `docs/api.md` and `examples/` where they list keys.
2. **Tests.**
   - A test pins every default against the table of `sizes.md` (the default configuration equals today's values).
   - Each key rejects a value outside its range with the documented text, accepts the ends of the range.
   - Same answer at other values: the oracle and the invariance scenarios (`tools/invariance/`) run with the
     smallest, a middle and the largest value of each key (receive slots 1, 64 and 65536; capacities at one
     message; a tiny held-datagram cap): same delivered sets, same verdicts. Where a small value makes a run
     slow but not wrong, that is stated, not skipped.
   - TSan and ASan/UBSan on the large and the small values (a slot count of 1 and of 65536 exercise the boundary).
3. **Enforcement.** A gate step `tools/check_sizes.py --check`: an integer literal of a size kind or an integral
   `constexpr` in `include/mdp/` or `src/mdp/` that is neither a key default nor listed in
   `tools/size_constants.txt` (wire constants and the unavoidable ones, each with a reason) fails the gate; a
   listed entry that no longer exists fails too. Self-test with fixtures in `tests/` (a new hardcoded size is
   caught; a listed one passes). The page `sizes.md` is generated from the same list or checked against it
   (`--check`), so the table cannot drift from the code.
4. **Not in scope.** Choosing better defaults (P5: raising receive slots to 8-64 k is now a configuration sweep,
   P5-S10, not a code change); making the wire constants configurable (a protocol change); times (see above).
5. **Speed.** A runtime-sized buffer instead of a compile-time array, or a bound read from a member instead of a
   constant, may change the generated code. These items are listed and checked by S6 (neutrality against the P4
   reference build with the default configuration); one that costs speed is reverted to a form that does not and
   noted.

## Files in scope

`include/mdp/config.h`, `src/mdp/`, `src/peer/` (flags), `tests/`, `tools/check_sizes.py`,
`tools/size_constants.txt`, `tools/gen_config_docs.py` and the generated pages, `docs/`, `examples/` (keys only),
`plans/m0-poc/p4a-code-review/sizes.md`, `run_tests.sh`.

## Exit criteria

- `python3 tools/check_sizes.py --check` is a gate step and green; its self-test pins that a new hardcoded size is
  caught.
- Every hardcoded tunable of the inventory is a key with a default equal to the old value, or is listed with a
  reason (wire, time with a ledger row); `sizes.md` has the table and the worked examples.
- The default configuration passes the whole suite unchanged; the smallest and largest value of each new key pass
  the oracle and invariance scenarios, the sanitizers included.
- `docs/config-keys.md` and the peer's flags list the new keys (generators `--check` green).

## Sweeps after the last edit

Full gate, heavy suite, mutation build; the neutrality takes of S6 are taken after this stage's last code edit.
