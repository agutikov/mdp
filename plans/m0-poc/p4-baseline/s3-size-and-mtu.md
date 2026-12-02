# P4-S3 — MDP versus message size and MTU

**Goal.** Two separate result sets: small-message IOPS and large-message bandwidth, with crossovers against framed TCP.

## Work

0. **Primary (`reqresp`, [Q-013](../../decisions/Q-013-primary-workload.md))**: 4 KiB request/response, requests per second, round trip p50/p99/p99.9, CPU per request versus `--outstanding` 1 … 4096, at MTU 1500 (1 KiB blocks, four per message) and MTU 9000 (4 KiB blocks, one); confirmation bytes per request (protocol-goals W-5); receiver socket drops per request (W-7); `--size` 4096 against 4096 + 64, one datagram against two (W-12); read and write forms.
1. **Small (`iops`)**: msg/s, packets/s, CPU/message, latency tail versus 64 B…1 KiB (P1a size model: block 1/4/8 KiB), MTU 1500/9000.
2. **Large (`bulk`)**: goodput GB/s, CPU/byte, message completion time, retransmitted-bytes share versus 1 MiB…64 MiB and 256 MiB (8 KiB blocks; reassembly memory, W-14), block size, MTU, socket buffers 128 KiB…16 MiB.
3. Variants: `original` (packets/s on the wire only, labelled), `unoptimized` (end of P1a), framed TCP, raw UDP.
4. Crossover points with framed TCP in each class; the size at which MDP changes from packet-rate-bound to bandwidth-bound (with profile evidence from S8 where needed).
5. Results are committed as `results/` tables + a page `p4-baseline/<stage>.md` (analysis in words, numbers from the table), every row with build commit, sweep file, repeat count, spread, fingerprint and eligibility; ineligible runs listed.

## Files in scope

sweeps, `results/`.

## Exit criteria

- Two curve sets and crossover table; every goodput number satisfies Q-003; spurious retransmits at 0 % loss reported (no flow control).

## Sweeps after the last edit

All sweeps of the stage re-run after the last edit.
