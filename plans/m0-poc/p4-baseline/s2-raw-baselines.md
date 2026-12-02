# P4-S2 — Raw baselines

**Goal.** TCP, UDP and framed-TCP reference curves for both classes.

## Work

1. `iops` class: msg/s and CPU/msg for 64 B…1 KiB: raw UDP (unbatched/batched), TCP framed (batching on/off), iperf2 UDP/TCP.
2. `bulk` class: GB/s and CPU/byte for 1 MiB…64 MiB: TCP (buffer sweep 64 B–128 KiB and up to 16 MiB), UDP (socket buffer sweep), framed TCP.
3. Offload on/off (owner-run `env/offload.sh`) as separate rows.
4. Results are committed as `results/` tables + a page `p4-baseline/<stage>.md` (analysis in words, numbers from the table), every row with build commit, sweep file, repeat count, spread, fingerprint and eligibility; ineligible runs listed.

## Files in scope

sweeps, `results/`.

## Exit criteria

- Curves per class with ceilings marked; crossovers among baselines noted.

## Sweeps after the last edit

Sweeps once more after the last data edit.
