# P3-S1 — Baseline peers (TCP, UDP, iperf2)

**Goal.** Comparable baselines that speak the same payload pattern, verification and summary schema as `mdp_peer`, so MDP is compared with like-for-like.

## Work

1. `tools/bench/udp_mmsg`: raw UDP with `sendmmsg`/`recvmmsg`, variants unbatched / batched (batch size flag), no reliability — labelled "wire rate" only.
2. `tools/bench/tcp_framed`: length-prefixed messages over TCP, send batching (`writev`/corking flags), one connection per peer pair (O-009), socket-buffer and `TCP_NODELAY` flags, buffer size sweep 64 B–128 KiB; message-oriented receive; verification and drain like `mdp_peer`. Language: C++ against the same payload/summary headers where practical; build with the project (not part of the library).
3. `iperf2` wrappers (`tools/bench/iperf.py`): TCP and UDP at matching sizes/durations, parsing its output into the run schema; version recorded in the fingerprint.
4. Profiles `iops` (64 B…1 KiB) and `bulk` (1 MiB…) supported by all baselines; both report primary metric by class (P1 S8 convention). `tcp_framed` also runs request/response with a given number of requests open and reports the round trip like `mdp_peer reqresp` (the comparison of [Q-013](../../decisions/Q-013-primary-workload.md), O-009).
5. All baselines emit the P2-S6 run record; verdicts of P2-S5 apply (UDP baselines: integrity/loss accounting only, no delivery guarantee claims).

## Files in scope

`tools/bench/`, `tests/bench/`, meson targets for the C++ baselines.

## Exit criteria

- Each baseline runs on loopback, verifies payloads and drains; bytes sent = bytes received on a lossless path (TCP) and within accounted loss (UDP); summary validates.
- Baseline binaries built in the gate; short runs in tests.

## Sweeps after the last edit

Gate; one short run per baseline and profile (outputs pasted).
