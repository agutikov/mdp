# P4 — Unoptimized baseline evaluation

**Goal.** Publish what MDP, as left by P1, actually does against TCP and UDP,
and find where it is limited — **before** changing anything (R-9).

Variants measured: `original` (tag, unreliable data — packets/s only, labelled
as such, Q-003), `unoptimized` (end of P1), `tcp-framed`, `udp-mmsg`, iperf2.

Primary workload: 4 KiB request/response ([Q-013](../../decisions/Q-013-primary-workload.md)); S3-S7 start with its
rows. The gaps of [../../protocol-goals.md](../../protocol-goals.md) each have a
row that shows them (W-1, W-2, W-3, W-5, W-7, W-11, W-12, W-14); the rows
describe, they do not fix (R-9).

## Stages (each = a set of sweep files from P3 + a results page + a short analysis)

| Stage | Brief | Output |
| --- | --- | --- |
| [S1 Environment characterization](s1-environment.md) | Machine, governor, cores/SMT/NUMA, NIC, loopback and veth limits with `iperf2`/`udp_mmsg` (the ceiling any MDP number is read against), noise floor of repeated runs. | `results/env.md`, noise bound used by later stages |
| [S2 Raw baselines](s2-raw-baselines.md) | TCP (buffer sizes), UDP (iperf2), raw `sendmmsg/recvmmsg`, framed TCP with batching: throughput and CPU vs message size. | Ceiling curves |
| [S3 MDP vs message size and MTU](s3-size-and-mtu.md) | Two separate result sets. **Small (`iops`)**: msg/s and packets/s, CPU/message, latency tail vs 64 B … 1 KiB and MTU. **Large (`bulk`)**: goodput GB/s, CPU/byte, message completion time vs 1 MiB … 64 MiB and MTU 576/1500/9000/65536, with socket buffer sweep (128 KiB … 16 MiB). Crossover points with framed TCP in each class, and the message size where MDP changes from packet-rate-bound to bandwidth-bound. | Two curve sets + crossover table |
| [S4 Loss and RTT](s4-loss-and-rtt.md) | Goodput and tail latency vs loss 0 … 90 % and RTT 0.1 … 50 ms; TCP under identical netem; MDP retransmission/confirmation overhead. | Resilience curves; where MDP wins/loses vs TCP |
| [S5 Latency–throughput](s5-latency-throughput.md) | Offered load 10 % … overload, open-loop; p50…p99.9; saturation behaviour (queue growth, stalls, fairness). | Load curves |
| [S6 Scalability](s6-scalability.md) | Peers 1…64 and topologies 1:1, N:1, 1:N, N:N; cores 1…unrestricted; per-peer fairness; peer-table and confirmation-state growth. | Scaling curves, bottleneck candidates |
| [S7 Recovery and failure](s7-recovery-and-failure.md) | Burst loss, outage, peer kill and reconnect, duplication, reordering; recovery times. | Recovery table; limitations list |
| [S8 Profiling](s8-profiling.md) | `perf record` flame graphs, allocation counts, lock contention, syscall counts for the configurations where S3–S6 show limits; one page per bottleneck. | Ranked bottleneck list with evidence: [bottlenecks.md](bottlenecks.md), results [s8-results.md](s8-results.md), `tools/profile/`, `results/profiles/` |
| [S9 Publish](s9-publish.md) | Baseline report: commands that re-take every number, raw measurement bundle policy (summaries committed, raw runs described), protocol limitations noted as findings. | Report; `results/` committed |
| [S10 Suite design](s10-suite-design.md) | R-27: inventory of everything S1-S9 measured; one entry point `./run_benchmarks.sh` (`preflight`, `plan`, `run`, `report`, `check`, `compare`); manifest, data layout, resume, generated versus curated report. | [Design](suite-design.md), [inventory](suite-inventory.md), `tools/bench/suite.toml` |
| [S11 Suite collection](s11-suite-collection.md) | `tools/bench/suite.py run`: every item sequentially, data in files, profile jobs scripted, coverage against the sweep table in the gate. | Collection phase |
| [S12 Suite processing](s12-suite-processing.md) | `report`: eligibility, noise, tables, plots, crossovers, hypotheses evidence, bottleneck ranking, anomaly flags, annotations; deterministic. | The generated P4 report |
| [S13 Suite proof](s13-suite-proof.md) | The suite proved without its long run (smoke end to end, resume, coverage) and the owner's procedure for the full run; the full run and its agreement with the manual results are the owner's (O-120). | [Proof page](suite-proof.md) |
| [S14 Suite close](s14-suite-close.md) | Guide, gate, hand-off to P5 and P6. | `tools/bench/README.md` |

S10-S14 (R-27, the owner's word: "after p4 we have a complete benchmark suite with single start point ... the
suite first runs all benchmarks (sequentially) collecting all data stored in files, then runs scripts processing
collected data and making final report - the automated p4") turn what S1-S9 did by hand into one command. S1-S9 keep
working as they are; every command they use is recorded on their pages because S10 builds the suite from them.

## Environment confirmation

The environment scripts of `tools/env` are written and tested against canned state, but their owner-run cycle is
pending (O-067). Until the owner confirms it, a row that needs `tc netem`, a veth MTU or an offload change is
marked "not run (environment not confirmed)", and the rows that loss, duplication, reordering or a data delay can
carry use loopback with the library's packet filter and `tools/udp_shim.py` (mapping and the part with no substitute:
[P3-S2 notes](../p3-bench-infra/s2-environment-scripts.md)); the rows are labelled with the method.

## Rules

- Single-parameter sweeps first; a two-parameter grid only where S3–S6 show an
  interaction, and then a small one.
- Every table row says: build commit, sweep file, repeat count, spread,
  environment fingerprint, eligible/ineligible.
- Limitations and anomalies are findings with witnesses (the register
  convention), not prose.
- No code changes to MDP in this phase except bug fixes filed as wrong answers
  (own commit, regression test); any such fix is a **new unoptimized build id**
  and the affected stages are re-run.

## Exit criteria

Every sweep of the P3 coverage table marked ready has run; the report answers
for each of H1 (message-oriented vs stream, only where tested), H4 (HOL
blocking under loss), H5 (batching/CPU) what the data says, or says "not
tested"; ranked bottlenecks feed P5; and `./run_benchmarks.sh` takes all of it unattended, with the report generated from the collected data and agreeing with the manual results inside the noise bound (S10-S14).
