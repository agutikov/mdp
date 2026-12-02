# Regressions: wrong answers that were fixed

Each row was a register row with a witness against the original build (tag
`mdp-original`, `tools/witnesses/F-NNN`); the fix moved it here and added a test
of the current library to the corpus (`tests/`, run by `./run_tests.sh`).

| Id | Wrong answer | Witness (original) | Test in the corpus | Fixed in |
| --- | --- | --- | --- | --- |
| F-005 | Sizes from the wire not checked against the datagram: out-of-bounds read, stale header bytes | `tools/witnesses/F-005` | `tests/test_malformed.cc`, `tests/test_wire.cc` (also under ASan/UBSan) | P1-S6 wire hardening |
| F-011 | Zero-size data message called `memcpy(nullptr, ..., 0)` | `tools/witnesses/F-011` | `tests/test_malformed.cc` (empty message dropped; UBSan build clean), `tests/test_wire.cc` | P1-S6 wire hardening |
| F-001 | Watermark was the highest confirmed id, not (smallest unconfirmed id) - 1 | `tools/witnesses/F-001` | `tests/test_windows.cc` (confirmation of one id never arrives), `tests/test_properties.cc` (watermark invariant over seeded sequences) | P1-S6 sender |
| F-012 | A restarted sender on the same address was dropped as stale (rate 0) and could be told that the old run's messages were its own (false confirmation) | `tools/witnesses/F-012` (run against the current build: before the fix it showed rate 0, stale drops, and a short run reported confirmed that the receiver had not delivered; its expected output now records the fixed behaviour) | `tests/test_restart.cc` (second run of a sender on the same address at full rate and short after a long run, invariance with and without the first run, receiver restart, restart with messages pending both ways, hello lost and delayed, explicit reset, the receiving rules datagram by datagram), `tests/test_wire.cc`, `tests/test_logging.cc` | P1a-A3b incarnation in every confirmation ([Q-008](../../decisions/Q-008-incarnation.md)) |
| F-016 | Not a wrong answer of the library: a test that read the speed of the build. With a 20 ms retransmission timeout the sender gave up messages (`messages_timed_out`) in a sanitizer build, so waiting for their confirmation could not end | the ASan run of `tests/test_restart.cc` at the commit before the fix (no witness script) | `tests/test_restart.cc` (long retransmission timeout, progress-based waits; green under ASan/UBSan and TSan) | P2-S2 |
