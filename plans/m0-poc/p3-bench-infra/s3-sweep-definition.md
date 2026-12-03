# P3-S3 — Sweep definition format

**Goal.** A sweep is one file: variants, one varied parameter, everything else pinned. The ideas' matrix becomes a list of sweep files, not a Cartesian product (R-3).

## Work

1. Format (TOML or YAML; parse with Python stdlib `tomllib` if TOML): `class` (`reqresp`|`iops`|`bulk`; `reqresp` is the primary class, [Q-013](../../decisions/Q-013-primary-workload.md)), `variants` (original, unoptimized, optimized, tcp-framed, udp-mmsg, iperf-tcp, iperf-udp), `vary` (parameter and values), `pinned` (everything else, including block size, `max_message_size`, checksum mode, build type), `repeats`, `warmup`, `duration`, `cores`, `environment` (loopback | netns | physical), `collectors`, eligibility rules.
2. Parser validates, rejects unknown keys, expands to concrete run plans (`tools/bench/plan.py --dry-run` prints them).
3. Matrix coverage table `sweeps/COVERAGE.md` (generated): each row of the ideas' table → sweep file(s) → status (ready / needs owner hardware (O-005) / out of scope); sizes use the P1a size model.
4. The primary workload first ([Q-013](../../decisions/Q-013-primary-workload.md)): `reqresp` 4 KiB sweep files for `--outstanding` 1 … 4096, MTU 1500 with 1 KiB blocks and MTU 9000 with 4 KiB blocks, loss 0 / 0.1 / 1 / 5 %, N:1 incast, the same pair carrying a 64 / 256 MiB transfer, `--size` 4096 against 4096 + 64 (protocol-goals W-12). `mdp_peer` gets an answer-size option for the read form (small request, 4 KiB answer) and the write form (4 KiB request, small answer), and an option that holds back one chosen message for a time through the packet filter (P4-S7, protocol-goals W-1).
5. Initial sweep files committed for single-parameter sweeps: message size, MTU, loss, RTT, peers, cores, socket buffers, topology, traffic pattern, offered load, offloads, TCP buffer; plus scenario sweeps (duplication, reordering, burst loss, outage, peer kill/restart, heterogeneous).

## Files in scope

`tools/bench/sweeps/` (the files, `matrix.toml`, the generated `COVERAGE.md`), `tools/bench/sweep.py` (parser), `plan.py`
(expansion, `--dry-run`), `coverage.py` (generator), `tests/bench/test_sweep.py`; `src/peer/`, `tests/peer/` and `docs/peer.md` for
the answer-size option.

## Exit criteria

- Every ready row of the coverage table expands to a valid plan; invalid files fail with a precise error; coverage doc `--check`ed.

## Sweeps after the last edit

Gate (parser tests, coverage `--check`).

## State

**Done.** Format, parser, expansion, 41 sweep files, the matrix and its coverage table, the answer-size option; defaults
O-070..O-074. The format is described in [tools/bench/README.md](../../../tools/bench/README.md) ("Sweeps"); evidence in the
[phase README](README.md).

- Located in `tools/bench/` (not a root `sweeps/`): the parser and the plan are process tools next to the baselines.
- Not built: the option that holds one chosen message back through the filter (P4-S7), see O-074.
- Left for S4: the runner that substitutes the placeholders of a plan (`{listen:NAME}`, `{addr:NAME}`, `{out}`, the calibrated
  reference rate), starts the environment commands and the drivers (`calibrate`, `restart`, `outage`, `heterogeneous`) that
  `plan.py` lists.
