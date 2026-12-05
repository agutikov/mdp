# P4a report: code review and refactor

Reference: the P4 build `5ad1091fd181949ea313d01b187d5c60195a03c4` (tag `mdp-unoptimized`). Final:
`8f5e0745f9154e15814f23f6b54eb1ca8e83e628` (tag `mdp-reviewed`), the build P5-S1 starts from
([brief](../p5-optimizations/s1-setup.md)); P5 is planned, not started. The closed phase is tagged `m0-p4a-closed`.
Exit criteria with commands, and the sweeps: [STATUS](../../STATUS.md), "P4a-S6".

## Found, by class

[review.md](review.md): 118 items.

| Class | Items | Outcome |
| --- | --- | --- |
| wrong answer | 8 | fixed with regression tests, F-061 to F-068 (CR-7, CR-8 otherwise than proposed) |
| mechanical | 89 | done (CR-83 otherwise than proposed) |
| API-touching | 11 | done as text changes; declaration changes left (O-132, O-133) |
| behaviour | 10 | parked, CR-109 to CR-118 (O-134) |

Filed beside the list, all open: [F-069](../findings/F-069-recovery-shorter-than-timeout.md) (recovery shorter than
the timeout, O-139), [F-070](../findings/F-070-eviction-callback-after-peer-count.md) (flaky test),
[F-071](../findings/F-071-retransmission-counted-before-sent.md) (retransmission counted when due, O-142),
[F-072](../findings/F-072-one-way-memory-step.md) (one memory verdict failure).

## Done

- Architecture pictures and sketches of split architectures ([docs](../../../docs/architecture/README.md),
  [sketches](../p5-optimizations/decomposition/README.md)).
- Review tools in the gate ([tool-output.md](tool-output.md)).
- The refactor; `src/mdp/protocol.h` removed.
- Seven size keys with the old values as defaults ([sizes.md](sizes.md), [keys](../../../docs/config-keys.md)).
- A second build named in the runner ([guide](../../../tools/bench/README.md)).

![threads](../../../docs/architecture/threads.svg)

Also: [datapath](../../../docs/architecture/datapath.svg), [state](../../../docs/architecture/state.svg),
[locks](../../../docs/architecture/locks.svg), [instance](../../../docs/architecture/instance.svg),
[sequence](../../../docs/architecture/sequence.svg).

## Checks now in the gate (`./run_tests.sh`)

| Check | Command |
| --- | --- |
| warnings, g++ and clang++ | `-Dsrc_warnings=gate` builds; `tools/review.py warnings --gate` |
| Core Guidelines | `tools/review.py tidy --gate` |
| cppcheck | `tools/review.py cppcheck --gate` |
| unused symbols | `tools/review.py unused --gate` |
| hardcoded sizes | `tools/check_sizes.py --check`, self-test `tests/sizes/` |
| pictures and inventory | `tools/gen_diagrams.py --check` |
| size keys at their ends | `python3 tools/invariance/run.py --repeat 1 --sizes corners` |

## Equivalence

```
results/p4a/build_pair.sh 5ad1091fd181949ea313d01b187d5c60195a03c4 8f5e0745f9154e15814f23f6b54eb1ca8e83e628
python3 results/p4a/equivalence.py build/p4a/ref/build/bench-release build/p4a/new/build/bench-release
...
equivalent: 12 wire runs and 60 peer runs (15 scenarios x 4 pairings) held every condition and equal the reference
```

Scenarios, counts, digests and what the fault filters did: [equivalence.md](../../../results/p4a/equivalence.md).
Not covered: no closing peer refuses a message; the wire scenario's peers are killed and send no closing notice;
timing is not compared; size keys are at their defaults.

## Neutrality (orientation only: AC, profile `performance`, governor `powersave`)

```
python3 results/p4a/neutrality.py takes build/p4a/ref build/p4a/new --runs runs/p4a
python3 tools/bench/suite.py compare results/p4a/reference results/p4a/final
29 common points: 29 compared, 29 inside the bound, 0 outside; 0 only in A, 0 only in B, 0 with no median on a side, 0 not compared because their states differ.
```

Every point with pairs, latency and CPU ratios: [neutrality.md](../../../results/p4a/neutrality.md);
[host state](../../../results/p4a/host.txt); [order of takes](../../../results/p4a/takes.csv).

| Sweep | Points | New/ref rate | Bound | CPU per unit new/ref |
| --- | --- | --- | --- | --- |
| reqresp 4 KiB, MTU 9000 form | 13 | 0.982 to 1.003 | 6 % | 0.993 to 1.012 |
| reqresp 4 KiB, MTU 1500 form | 13 | 0.979 to 1.011 | 6 % | 1.002 to 1.023 |
| one-way 64 B / 1 KiB | 2 | 0.975 / 0.991 | 6 / 9 % | 1.001 / 1.012 |
| one-way 1 MiB | 1 | 1.008 | 5 % | 0.999 |

- All inside the bound; nothing bisected or reverted. This is not a result-state claim (O-146, with the commands to
  take it again).
- Spread above the bound: MTU 1500 at 2048 and 4096 open.
- Final slower in all five pairs, inside the bound: one-way 64 B (0.975), MTU 9000 at 2048 (0.995), MTU 1500 at 512
  (0.995) and 1024 (0.979). CPU per request at MTU 1500 is above 1 at all points. Neither claimed nor excluded.
- Median round trip differs by histogram buckets at MTU 9000 / 8 (1.100) and MTU 1500 / 32 (1.286) and 128 (1.071);
  per-run values are in the `runs.csv` files of the two folders.
- F-071: no message was given up in any run of either build. Data datagrams were resent in both (table at the end of
  `neutrality.md`).
- F-072: one final-build run failed `bounded_memory`; final 1 of 21, reference 0 of 20
  ([memory.md](../../../results/p4a/memory.md)). `tools/witnesses/F-072/run.sh` prints
  `bounded_memory fail: unexplained memory grows 17.33 MiB over the last third (1160 samples, 1174079 messages), limit 16.00 MiB`.

## Weaker than the rules ask

- Not every S4 commit was built and tested on its own.
- TSan was not run for every S4 commit touching a lock or thread boundary; the gate on the later tree covers the
  result.
- The gate runs size invariance with all new keys smallest and all largest only (`--sizes all` is by name).
- Invariance and oracle runs never send a closing notice.

## Open

Moved to the [milestone](../README.md), "From P4a": F-069 and F-070 (TSan flakes: run again and name), the older
`stop_sequence` (F-023, F-035), F-071 (changes what a loss scenario can show), F-072, **unverified**: `stop()` and
`receive()` timeouts near `milliseconds::max()` are not covered by the F-067 fix; the parked review items; defaults
O-128 to O-146.
