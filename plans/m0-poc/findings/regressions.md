# Regressions: wrong answers that were fixed

Each row was a register row with a witness against the original build (tag
`mdp-original`, `tools/witnesses/F-NNN`); the fix moved it here and added a test
of the current library to the corpus (`tests/`, run by `./run_tests.sh`).

| Id | Wrong answer | Witness (original) | Test in the corpus | Fixed in |
| --- | --- | --- | --- | --- |
| F-005 | Sizes from the wire not checked against the datagram: out-of-bounds read, stale header bytes | `tools/witnesses/F-005` | `tests/test_malformed.cc`, `tests/test_wire.cc` (also under ASan/UBSan) | P1-S6 wire hardening |
| F-011 | Zero-size data message called `memcpy(nullptr, ..., 0)` | `tools/witnesses/F-011` | `tests/test_malformed.cc` (empty message dropped; UBSan build clean), `tests/test_wire.cc` | P1-S6 wire hardening |
| F-001 | Watermark was the highest confirmed id, not (smallest unconfirmed id) - 1 | `tools/witnesses/F-001` | `tests/test_windows.cc` (confirmation of one id never arrives), `tests/test_properties.cc` (watermark invariant over seeded sequences) | P1-S6 sender |
