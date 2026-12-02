# Q-006 — Raw bytes live in plain buffer classes and spans, not `std::vector`

**Decision.** `std::vector` holds elements (ids, structs, entries), not raw data.
Raw bytes (payloads, datagrams, serialized headers) are held by a small custom
owning buffer class (`mdp::buffer`: move-only, size and capacity, `data()`,
`span()`/`cspan()`, built from a span by one explicit copy, created in one
place so a pool or iovec chain can replace it later) and are passed around as
`std::span<const std::byte>` / `std::span<std::byte>` views. Shared ownership of
a payload between transmissions is `std::shared_ptr<const mdp::buffer>`.
`std::vector<std::byte>` / `<uint8_t>` / `<char>` do not appear in `include/`
or `src/`; a gate check greps for them. Tests follow the same rule for raw
data where a buffer or span fits (`std::array` for fixed vectors is fine).

**Why.** Owner ruling R-13. A plain buffer states intent, avoids value-init and
growth semantics, and is the seam for the later iovec/refcounted buffer
sequences of the ideas, without redesign now (Q-002: no optimization).

**Not covered.** `std::vector<uint64_t>` of confirmation entries and similar
typed element lists stay vectors.
