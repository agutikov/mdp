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
