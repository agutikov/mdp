# P1-S6b — Raw data in buffers and spans, not vectors

**Goal.** Apply [Q-006](../../decisions/Q-006-raw-bytes-are-buffers-not-vectors.md)
(R-13) everywhere. Behaviour and wire format unchanged.

## Work

1. `include/mdp/buffer.h` (created in S6 for new code; finish here): owning,
   move-only, `size()`, `capacity()`, `data()`, `span()`/`cspan()`, `resize` within
   capacity only, construction from a span (explicit copy) and from size
   (uninitialised-or-zeroed, stated); single allocation point.
2. Migrate the remaining raw-data vectors: public `message` payload,
   `send()` signature (`std::span<const std::byte>`, already so), the shared
   payload in the sender, the receive path (`deliver`, reassembly later),
   `mdp_transmission::data`, serialization helpers (write into a `span`),
   `src/peer/` load generator and verifier, tests and helper programs.
3. Gate step `tools/check_no_byte_vectors.sh`: no `std::vector<std::byte>`,
   `<uint8_t>`, `<unsigned char>` or `<char>` in `include/ src/ tests/ examples/`
   (documented exceptions, if any, listed in the script with a reason).
4. Unit tests of `buffer` (move, span views, bounds, copy-from-span).

## Exit criteria

Gate green incl. sanitizers; invariance harness and S6 property/integration
tests unchanged; the new check passes; no `std::vector` of raw bytes remains.

## Sweeps after the last edit

Gate; invariance harness; heavy suite once.
