# P6-S4 — TCP versus MDP

**Goal.** Throughput and latency versus message size, MTU, loss, RTT, peers and cores, with the crossover points and
an honest account of where MDP loses (R-10: no obligation to win everywhere).

## Work

1. Page `04-size-and-mtu`: the `iops` and `bulk` classes as separate curve sets with the ceilings marked; the
   crossover with framed TCP in each class; the message size where MDP changes from packet-rate-bound to
   bandwidth-bound (from the profiles, not from the curve alone).
2. Page `05-loss-and-rtt`: goodput and tail versus loss and RTT, TCP under the same conditions; the method of every
   row (netem, or the library filter / shim) in the row; rows that need the owner's cycle say "not run" with the
   command. Where only the filter substitute ran, the page says what it cannot show.
3. Page `06-peers-and-cores`: peer count and topologies, cores, fairness, peer-table and state growth.
4. Per page, "where MDP loses and why" as a short list, each with its evidence (a row, a profile or a finding),
   and "where MDP wins" the same way; "not tested" is a legal entry.

## Files in scope

`report/`.

## Exit criteria

- Each crossover is a number from a table with its command; each loss has an explanation that a profile or a
  finding supports, or the explanation is "not explained" and says so.

## Sweeps after the last edit

Generators `--check`; link check.
