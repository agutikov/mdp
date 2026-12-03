# F-014 — `retransmitted_bytes_share` reads near zero when the peer's own filter drops datagrams

**Where.** `src/peer/runner.cc` (summary): the share is
`(tx_data_bytes - first_transmission_bytes) / tx_data_bytes`. The library's
`tx_data_bytes` counts datagrams that left the filter, not those the filter
dropped, so a dropped first transmission cancels a retransmission in the
numerator: with `--drop-rate` the field understates the retransmitted share by
the drop rate (here a factor of 70). With kernel or `tc netem` loss the counter
is exact, so only runs that use the peer's own fault filter are affected, which
is every loss run of the P1 tests and of the report.

**Witness.** `tools/witnesses/F-014/run.sh` (current build): 10 messages of
1 MiB, `--drop-rate 0.10`; output (also `expected.txt`):

```
sender retransmitted blocks: yes
filter dropped datagrams: yes
retransmitted_bytes_share below a tenth of the retransmitted block share: yes
```

stderr of the same run (the retransmitted count varies by a few between runs):
`blocks_sent 7230 blocks_retransmitted 673 real share 0.0852 reported share
0.001146`. `blocks_sent` equals the number of first transmissions because the
datagrams the filter drops are not counted and the retransmissions replace them.

**Status: confirmed (wrong answer in a reported metric; the library counters
are right).** Found while taking the report examples in P1-S9; not fixed there
(S9 builds nothing). The fix is in the peer (count the filter's drops, or
compute the share from `blocks_retransmitted`) and moves the row to
`regressions.md` with the witness turned into a check in `tests/peer/`.
Kind: bug. Until fixed, a number from this field is not quoted from runs with
`--drop-rate`, `--dup-rate` or `--corrupt-rate`.

**Definition settled in P2-S1** (`docs/metrics/07-protocol-overhead.md`, `retransmitted_share`): retransmitted bytes over datagram bytes sent, both counted where the library decides to send, before any packet filter; filter duplicates are copies, not retransmissions (O-039). The check `predicate_retransmitted_share` in `tests/metrics/metric_checks.py` takes the numbers of this witness as its violating example; the fix is in P2-S3.

**Fixed in P2-S3.** The library keeps `tx_decided_packets`, `tx_decided_bytes`,
`tx_decided_retransmission_packets` and `tx_decided_retransmission_bytes`, taken
where the sender prepares a datagram, before the packet filter; the peer's
`retransmitted_bytes_share` is the ratio of the last two bytes counters. The
witness `tools/witnesses/F-014/run.sh` now prints that the share is that ratio
and no longer a tenth of the block share (`expected.txt`); the regression test is
`retransmitted_share_with_filter` in `tests/peer/run_peer_tests.py`, and the
check `retransmitted_share_peer_field` applies to every run of
`tests/metrics/run_metrics.py`, those with the peer's fault flags included.
Row moved to [regressions.md](regressions.md).
