# Baselines

What MDP is measured against, on the same payloads and with the same outputs as `mdp_peer`.

| Baseline | What it is | Build | Self-test |
| --- | --- | --- | --- |
| `udp_mmsg` | raw UDP, `sendmmsg`/`recvmmsg`, a message cut into datagrams of `--chunk`, `--batch` 1 (unbatched) to many; no reliability | meson target `tools/bench/udp_mmsg` | `meson test -C build bench` |
| `tcp_framed` | 4-byte length-prefixed messages over TCP, one connection per sender/receiver pair, `--batch` frames per `writev`, `--cork`, `--nodelay`, `--bufsize` 64 B to 128 KiB per `read` | `tools/bench/tcp_framed` | same |
| `iperf.py` | iperf2 (`iperf` in PATH, version 2.x) on loopback, TCP or UDP; its numbers are parsed into a run record | none | same; skipped with a message when iperf2 is absent |

Run one pair as a run record (`run.json` and `series.csv`, checked by `tools/validate_run.py`), with the collectors of
`tools/collect` attached to both processes:

```
python3 tools/bench/baseline.py tcp_framed --out /tmp/r --pattern reqresp --size 4KiB --outstanding 64 --count 20000
python3 tools/bench/baseline.py udp_mmsg   --out /tmp/r --profile bulk --count 50 --rate 100
python3 tools/bench/iperf.py tcp --out /tmp/r --size 1024 --count 100000     # or: iperf.py udp --rate-bps 1e9 --duration 5s
python3 tools/bench/iperf.py --version                                       # "unavailable (reason)" and status 3 when there is none
```

`baseline.py` finds the binaries in `build/tools/bench` (or `--bench-dir`, `MDP_BENCH_DIR`) and `mdp_peer` in
`build/src/peer` (or `--peer`, `MDP_PEER`): the verdicts of every run are judged by `mdp_peer --evaluate`, the one place
the rules are written. Exit status: 0 written and no verdict failed, 1 a verdict failed, 2 the run or the record is broken,
3 unavailable.

## What they share with mdp_peer

* the payload: header, fill and CRC-32 of `src/peer/payload.*`, the per-source sequence rules of `src/peer/verifier.*`, the
  summary, verdict evidence and CPU window of `src/peer/summary.*`, `verdicts.*`, `cpu.*`, `sampler.*`. These do not include
  the library (`tools/check_baselines.sh` holds it: the only header of `include/mdp` a baseline sees is `histogram.h`, the
  percentile estimator, and nothing links `libmdp`).
* the flags that name a load: `--pattern`, `--profile` (`iops` 64 B, `bulk` 1 MiB), `--size`, `--count`, `--duration`,
  `--outstanding`, `--rate`, `--expect-sources`, and the outputs `--json`, `--csv`, `--summary-csv`, `--verdicts`.
* `--hold`: after the outputs are written the process prints `holding` and waits for its standard input to close; `baseline.py`
  uses it so that the collectors take their last sample of a live process with its final memory (the verdicts compare it with
  the process's own last reading), whatever the load of the host.
* a corrupted-byte negative test: `--inject-corruption N` flips one bit of every Nth message after its checksum; the
  receiver's integrity verdict fails and its exit status is 1.

## What differs, and the labels

* Neither transport confirms a message. At the end of a run the receiver sends the sender a report (the number of good
  messages of its stream); the sender counts those messages as confirmed and the rest as timed out. Over loopback TCP
  nothing is lost; raw UDP loses what the socket buffers drop, and that fails `loss_accounting` honestly.
* `udp_mmsg` has no delivery guarantee: its rates are labelled `wire rate`. `tcp_framed`'s sender is `wire rate` (bytes
  handed to the kernel), its receiver `goodput` (verified).
* iperf2 does not fill, number or check the data: `verify` is false, `integrity` and `unique_delivery` are unavailable, the
  run is not eligible for goodput claims, every rate is labelled `wire rate`. A message is one write of `--size` bytes.
  The version of iperf is in the fingerprint (`tools.iperf`) and in `library_config`.
* A message is one `send()` or `receive()` of the application; `cpu_ns_per_msg` counts the responses a responder sends.

Numbers from a laptop on the `balanced` profile are orientation only (see the benchmark rules in CLAUDE.md).

# Sweeps

A sweep is one TOML file in `tools/bench/sweeps/` (Python 3.11 or later reads it with `tomllib`): variants, ONE varied
parameter, everything else pinned. The matrix of the benchmark plan is a list of such files, not a Cartesian product.

```
python3 tools/bench/sweep.py FILE...               # validate (all errors of a file, each with the table and the key)
python3 tools/bench/plan.py FILE... --dry-run      # every run: environment commands, build, processes' command lines
python3 tools/bench/plan.py --all --summary        # one line per committed file: class, status, points x variants x repeats
python3 tools/bench/plan.py FILE --json            # the same as JSON (what a runner reads)
python3 tools/bench/coverage.py [--check]          # sweeps/COVERAGE.md: each entry of the matrix -> files -> status
python3 tests/bench/test_sweep.py                  # parser, plans, matrix (gate step)
```

```toml
name = "reqresp_loss"            # the file name without .toml
description = "..."
class = "reqresp"                # reqresp | iops | bulk
status = "ready"                 # ready | needs_owner_hardware | out
reason = "..."                   # required unless ready
needs = ["O-067"]                # owner-ledger ids, required for needs_owner_hardware
labels = ["loopback-only"]       # text carried into every result of the file
variants = ["unoptimized"]       # see the table below

[vary]                           # exactly one parameter, at least two values, in this order
parameter = "loss"
values = [0, 0.1, 1, 5]          # numbers or text with units: "4KiB", "10ms", "0.1%"

[pinned]                         # every other parameter without a default; the others may be pinned too
pattern = "reqresp"
size = "4KiB"
outstanding = 64
cores = 4                        # the CPUs the processes of a run may use together: the same for every variant
mtu = 9000
block_size = "4KiB"              # MDP: also max_message_size ("max"), checksum, buildtype

[run]
repeats = 5                      # at least 3
warmup = "2s"                    # left out of the rates, shorter than the duration
duration = "10s"

[environment]
kind = "loopback"                # loopback | netns | physical
loss_via = "library"             # loopback only: library (mdp_peer's filter) or shim (tools/udp_shim.py)

[spread]                         # what two invocations of the sweep agree within
statistic = "range_over_median"  # or iqr_over_median
limit = "10%"

[collectors]                     # optional: sections of the collectors' document; process, kernel, derived always
[eligibility]                    # optional: what makes a run ineligible; verdicts always
```

Parameters (`sweep.py` `PARAMS`: unit, range and default of each): `pattern`, `size`, `answer_size`, `block_size`
(`from_mtu`: the network form of the MTU, 1 KiB at 1500, 4 KiB above), `max_message_size`, `checksum`, `buildtype`, `mtu`,
`loss`, `rtt` (`native` or a time), `peers`, `topology` (`1:1`, `N:1`, `1:N`, `N:N`; N is `peers`), `cores`, `sockbuf`,
`outstanding`, `offered_load` (percent of the closed-loop maximum the runner calibrates for the same point, `max`, or
`overload` = 150 % of it), `offload`, `tcp_buffer`, `transfer` (a large transfer to the same responder, one message at a
time), `duplication`, `reorder`, `burst_loss` (`"PCT:LEN"`), `outage`, `burst_drop` (datagrams dropped once in a burst),
`peer_restart` (seconds a killed responder stays down), `heterogeneous` (named per-peer recipes).

## Classes

Reports and plots never share an axis across classes.

| Class | Result | Rules the parser holds |
| --- | --- | --- |
| `reqresp` | requests per second, round trip p50/p99/p99.9, CPU per request (the primary workload) | pattern `reqresp`, `outstanding` pinned or varied, any size |
| `iops` | messages per second, CPU per message, tail latency | pattern `uni` or `bi`, sizes 64 B to 1 KiB |
| `bulk` | goodput in GB/s, CPU per byte | pattern `uni` or `bi`, sizes 1 MiB and up |

## Variants

| Variant | What | Builds with | Takes | Label |
| --- | --- | --- | --- | --- |
| `original` | the preserved original: positional arguments `LISTEN_ADDR PORT [PEER_ADDR PORT]` only, 1 KiB datagrams, killed when the duration is over | `tools/build_original.sh` (tag `mdp-original`) | `cores` only; size 1 KiB, pattern `uni` | unreliable data, packets per second only, not verified |
| `unoptimized` | this tree, `mdp_peer` | `tools/bench_build.sh` | every parameter | |
| `optimized` | the tree with the kept optimizations (tag `mdp-optimized`) | `tools/bench_build.sh` | as `unoptimized` | not listable until the tag exists |
| `tcp_framed` | length-prefixed messages over TCP, one connection per pair | `tools/bench/tcp_framed` | no answer size, transfer, burst drop, restart; loss only from netem | goodput at the receiver |
| `udp_mmsg`, `udp_raw` | raw UDP, 32 datagrams per call, or 1 | `tools/bench/udp_mmsg` | as `tcp_framed` plus socket buffers; loss by the shim | wire rate, no reliability |
| `iperf_tcp`, `iperf_udp` | iperf2 pair driver `iperf.py` | none (iperf2 in PATH) | size, cores, socket buffer, offered load (UDP), network; one pair; UDP at most 65507 B | wire rate, not verified, not eligible |

A variant that does not honour a parameter of the sweep (a non-default pinned value or the varied one) fails the file.

## Environments and status

`loopback` (MTU 65536; `tools/env/loopback.sh check`), `netns` (`tools/env/netns.sh`, `netem.sh`, `offload.sh`, `sysctl.sh`;
the MTU is pinned or varied, at most 65535), `physical` (the owner's hosts, `description` says which). On the loopback,
loss, duplication, reordering, burst loss and an outage need `loss_via`; an MTU other than 65536 is a network form that only
the block size reproduces and the file carries the label `loopback-only`.

`ready` runs on this host without anything only the owner can set up; a file that needs namespaces, netem, offloads, a
round trip time or socket buffers above `net.core.rmem_max` is `needs_owner_hardware` (and cannot be `ready`, nor the
reverse). `plan.py --dry-run` prints the environment commands of a run (`tools/env`) and the command line of every process;
the plans of every file are checked against the flags of the built programs and against the `--dry-run` of the environment
scripts.

Rows of the matrix that are not a configuration of the library are `out` in `sweeps/matrix.toml` with their reason; the
coverage table `sweeps/COVERAGE.md` is generated (`coverage.py`), and `--check` also compares `matrix.toml` with the table of
the ideas, so a changed matrix or a file that stops covering a value fails the gate.
