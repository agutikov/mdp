# P6-S6 — Bottlenecks, headroom, limitations

**Goal.** What limits the optimized build, how much is left, and what the protocol cannot do, each with its evidence.

## Work

1. Page `08-bottlenecks`: the ranked list from the P5-S12 profiles of the optimized build: each entry with its
   flame graph or counter table (source and render with hash), the command, the class (implementation /
   protocol-inherent / configuration / out of scope by R-7) and the **estimated headroom** (the share a profile says is
   left, a range, never a promise).
2. The limitations section is derived from the findings register: each open row with its witness and owner-visible
   disposition; nothing in prose that the register does not hold.
3. The R-7 items (io_uring, zero-copy, multithreading) appear only as: what the profiles suggest, as a proposal.

## Files in scope

`report/`.

## Exit criteria

- Every entry has a command and a profile; every limitation names a finding id; the headroom numbers are
  traceable to a profile.

## Sweeps after the last edit

Generators `--check`; link check.
