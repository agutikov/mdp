# Owner ledger

Questions that wait for the owner. Ids are sticky. Where there is a **default**
it stands until the owner revises it, and is listed here so it can be reviewed.
Nothing blocks on these; the stage that needs the answer takes the default.

| Id | Question | Default taken | Needed by |
| --- | --- | --- | --- |
| O-001 | Test framework for unit tests. | None: plain Meson test executables with a tiny in-tree assertion header; no new dependency. | P1-S0 |
| O-002 | May the library expose an optional packet filter hook (drop / duplicate / reorder / delay on TX and RX) so loss tests run without root? | Yes, off by default, in config; used by tests and `mdp_peer --drop-rate`. `tc netem` stays the reference for P3/P4. | P1-S6 |
| O-003 | "Received" vs "delivered" confirmation: how represented on the wire? | Keep the existing confirmation entry (flag `DELIVERED` at the id's top byte) as the packet-level *received* confirmation that stops retransmission; add *delivered* (application consumed it) as a second entry type on a free flag bit. | P1-S6 |
| O-004 | Peer restart / stale packets (session identity), and idle peer eviction (former `TODO.md`: "how to drop connection?"). | Out of M0. P1 adds idle eviction only when nothing is buffered, documents the re-creation limitation, and does not add session ids (R-7: no protocol redesign). | P1-S6 |
| O-005 | Which network is available for P4: loopback only, veth/netns, or a physical pair of hosts (and its NIC/MTU)? | Loopback and veth/netns. Physical-network rows of the matrix are marked "not run" until the owner provides hosts. | P3 |
| O-006 | One-way latency needs a common clock. | Same-host runs only (loopback, netns); across hosts report RTT and confirmation time only. | P2 |
| O-007 | Output formats. | CSV time series per run plus one JSON summary per run, schema versioned in-tree. | P1-S4 |
| O-008 | Repository layout from `ideas/ideas.md` §9 (`include/mdp/`, `src/protocol/`, …). | Only what the P1 split needs: `include/mdp/*.h`, `src/mdp/*`, `src/peer/`, `tests/`, `tools/`. Full layout is M1. | P1-S2 |
| O-009 | Comparison against TCP: framed TCP baseline with a length prefix and batching, one connection per peer pair. | As stated. | P3 |
| O-010 | Is `mdp_peer` allowed to be rewritten freely (CLI is not an interface)? | Yes. | P1-S8 |
| O-011 | IPv6: the receiver's address array is IPv4-sized (`sockaddr_in`), so only IPv4 works; the former `TODO.md` asked for "library initialize for ipv4 or ipv6". Required in M0? | No. IPv4 only in M0, stated in the docs; IPv6 is a roadmap item (M2). Peers are still addressed by Asio endpoints, so nothing in P1 forecloses it. | P1-S5 |
| O-012 | Application-shaped workloads from the former `TODO.md`: huge object/file transfer (writes with offset vs sequence of appends), userspace block device and flat filesystem as benchmark targets. In the P3 matrix? | No: the matrix stays message size x rate x pattern (R-3). The workloads are on the roadmap (M6, application benchmarks). | P3 |
