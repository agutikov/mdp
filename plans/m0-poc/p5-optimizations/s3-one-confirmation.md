# P5-S3 — One confirmation per message (W-4)

**Goal.** Build the ruled change of [Q-014](../../decisions/Q-014-delivered-is-received.md) (R-24, O-036): the
second confirmation leaves the protocol, `received_by_peer` becomes `delivered`. It comes first: it removes the
largest cost of the baseline (the delivered-entry repeats, R-2; the sender's awaiting records, part of S-1) and
changes every later profile.

## Work

1. **Examples before code** (CLAUDE.md "design before building"): worked packet sequences for the new exchange
   with the states they produce: one message and its confirmation, a lost confirmation, a block message with a
   bitmap, the stop sequence's closing notice and the last confirmations (P2-S5c), a restart (Q-008); updated
   in `open_questions/reliability-design.md`.
2. **Wire**: entry `0x08` removed; receiver without delivered entries and repeats; `receive()` sends nothing;
   sender finishes a message at its confirmation (`0x40` or the bitmap), no awaiting records, no second deadline.
3. **API and configuration**: event and state `received_by_peer` renamed `delivered`; `delivered_by_peer`,
   `delivery_timeout` and the keys `delivered_repeats`, `delivery_timeout` removed; incarnation clause lapses;
   no backward compatibility.
4. **Statistics and docs follow**: counters of delivered entries removed, stats schema version raised
   (generator, `--check`), `docs/` rewritten in the current state (no mention of the old form), config-keys page
   regenerated; the metric catalogue (`docs/metrics/02-goodput.md`, verdict fields) rewritten: `messages_delivered_by_peer`
   removed, `messages_confirmed_received` renamed `delivered`; the verdict rules, the mutation tests and the oracle
   follow, each by the check that fails when it stops being true.
5. **Stop sequence**: the promise "what was confirmed reaches `receive()` unless the application does not take it
   in time" is kept; its tests pass unchanged except for the names. F-023 is unaffected and stays open (O-098).
6. **Measurement**: the P4 sweeps that carry the primary workload (4 KiB request/response) and the `iops`
   class, A/B against `unoptimized-peer`; the memory of the receiver and the socket drops are reported (the
   P1a-A2 numbers 39 % and 270-350 MiB are the expectation, not a requirement: the measurement says what it
   says). F-015 closes; the open question `delivered-best-effort` closes.

## Files in scope

`src/mdp/` (sender, receiver, windows, messaging, context), `include/mdp/` (names, events, config, stats),
`src/peer/`, `tests/`, `docs/`, generators, `plans/`.

## Exit criteria

- The delivered set and bytes equal the unoptimized build's on every invariance scenario; the sanitizer builds,
  the mutation build and the heavy suite pass; no document or schema names the removed entry, event or keys.
- Before/after sweeps with spread against the noise bound; the delta is named `opt-confirm-1`.
- The metric catalogue and verdicts are rewritten (a generator `--check` fails on the old names).

## Sweeps after the last edit

Full gate and the heavy suite on the last commit; the P4 primary-workload and `iops` sweeps; re-profile
(P4-S8 command) before S4 is chosen.
