# Q-012 — Socket buffer sizes: read back, warned, reported

**Decision.** The owner's ruling for O-033: yes. After setting
`socket_receive_buffer` and `socket_send_buffer` the instance reads back what
the kernel accepted, logs a warning at construction when it accepted less than
configured (`[socket] receive buffer: N bytes configured, the kernel accepted M
(capped by net.core.rmem_max)`; the same for the send buffer and `wmem_max`),
and reports both accepted sizes in the statistics (new instance-only section
`socket`: `socket_receive_buffer`, `socket_send_buffer`; schema version 8,
CSV columns after the io counters, empty in peer rows). Tested in
`tests/test_logging.cc` (a request of 1 GiB is capped to the host's sysctl and
warned once per buffer; 128 KiB is accepted and not warned). Documented in
`docs/statistics.md` and the generated `docs/config-keys.md`.

Linux detail: `getsockopt()` reports twice the accepted size (the second half
is the kernel's bookkeeping); Asio's `get_option()` halves it back, so the
statistics show the accepted size. A 1044-byte datagram takes 2304 bytes of
that accounting on loopback (measured in P1a-A2), so an accepted 4 MiB holds
about 3640 such datagrams.

**How the buffer can be made larger** (the owner's question with the ruling;
none of it is done by the library):

| Way | What it takes | Effect |
| --- | --- | --- |
| Raise the host limit | `sudo sysctl -w net.core.rmem_max=33554432 net.core.wmem_max=33554432` (now), a file in `/etc/sysctl.d/` (persistent); root, the owner's | The configured 16 MiB is accepted (about 14500 datagrams of 1 KiB); applies to every process on the host |
| `SO_RCVBUFFORCE` / `SO_SNDBUFFORCE` | The process needs `CAP_NET_ADMIN` (e.g. `sudo setcap cap_net_admin+ep mdp_peer`); the library would try them first and fall back | Ignores `rmem_max` for this socket only; a capability on a binary is a security decision; not built (ledger O-035) |
| Larger blocks | `block_size` 4 or 8 KiB | Less accounting per payload byte, fewer datagrams per message; same bytes |
| Need less | Fewer messages in flight (`mdp_peer --outstanding`), flow control (receiver window in confirmations, roadmap M2) | The burst never exceeds what the buffer holds |

**Applies to.** `src/mdp/context.cc`, `include/mdp/stats.h`, the statistics
schema, the peer's `--sockbuf` users.
