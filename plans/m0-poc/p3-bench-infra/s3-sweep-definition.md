# P3-S3 — Sweep definition format

**Goal.** A sweep is one file: variants, one varied parameter, everything else pinned. The ideas' matrix becomes a list of sweep files, not a Cartesian product (R-3).

## Work

1. Format (TOML or YAML; parse with Python stdlib `tomllib` if TOML): `class` (`iops`|`bulk`), `variants` (original, unoptimized, optimized, tcp-framed, udp-mmsg, iperf-tcp, iperf-udp), `vary` (parameter and values), `pinned` (everything else, including block size, `max_message_size`, checksum mode, build type), `repeats`, `warmup`, `duration`, `cores`, `environment` (loopback | netns | physical), `collectors`, eligibility rules.
2. Parser validates, rejects unknown keys, expands to concrete run plans (`tools/bench/plan.py --dry-run` prints them).
3. Matrix coverage table `sweeps/COVERAGE.md` (generated): each row of the ideas' table → sweep file(s) → status (ready / needs owner hardware (O-005) / out of scope); sizes use the P1a size model.
4. Initial sweep files committed for single-parameter sweeps: message size, MTU, loss, RTT, peers, cores, socket buffers, topology, traffic pattern, offered load, offloads, TCP buffer; plus scenario sweeps (duplication, reordering, burst loss, outage, peer kill/restart, heterogeneous).

## Files in scope

`sweeps/`, `tools/bench/plan.py`, `tests/bench/`.

## Exit criteria

- Every ready row of the coverage table expands to a valid plan; invalid files fail with a precise error; coverage doc `--check`ed.

## Sweeps after the last edit

Gate (parser tests, coverage `--check`).
