# P3-S2 — Environment scripts (netns, netem, offloads, CPU)

**Goal.** Controlled network and CPU conditions as scripts with `up`, `down`, `show`, `check` and `--dry-run`. **Written, never run by the agent** (host rules): the owner runs them.

## Work

1. `tools/env/netns.sh`: two namespaces + veth pair (addresses, MTU 576/1500/9000/65536), optional bridge; `lo` variants documented (the host's `lo` had a netem qdisc earlier: `check` verifies it is absent or as configured).
2. `tools/env/netem.sh`: loss (uniform/gilbert/burst), delay/jitter (RTT 0.1–50 ms via both directions), duplication, reordering, rate limit; parameters read back with `tc -s qdisc` in `check`.
3. `tools/env/offload.sh`: `ethtool -K` GSO/TSO/GRO on/off with read-back; `tools/env/sysctl.sh`: socket buffer limits (`rmem_max`, `wmem_max`, `udp_mem`), busy poll; each prints the current value first and the restore command.
4. `tools/env/cpu.sh`: governor/turbo/SMT checks and the commands to set `performance`, CPU isolation hints (`isolcpus`/`taskset` sets), IRQ affinity notes; `check` fails when the governor is not the one the sweep demands.
5. Every script: `--dry-run` prints each command; idempotent `up`; `down` restores; shellcheck-clean (gate step if `shellcheck` exists, else a loud skip).
6. The owner-run log of one `up`/`show`/`check`/`down` cycle is pasted into the stage report by the owner or the agent after the owner runs it.

## Files in scope

`tools/env/` (scripts, `lib.sh`, `README.md` for the owner), `tests/env/` (the test and the dry-run golden files), the gate step in `run_tests.sh`.

## Exit criteria

- Dry-run goldens reviewed; `check` modes are testable without root (they read state).
- Owner-run cycle confirmed (recorded), otherwise the stage stays "written, awaiting run".

## Sweeps after the last edit

Gate (dry-run goldens, shellcheck); no root commands executed by the agent.

## State

**Written; the owner-run cycle is pending (O-067).** The agent ran only `--dry-run` and the read-only `show` / `check`
on this host's loopback.

- Scripts: `netns.sh`, `netem.sh`, `offload.sh`, `sysctl.sh`, `cpu.sh` (never changes anything: prints the commands),
  `loopback.sh` (`show` / `check` of lo without root), shared `lib.sh`; the earlier `mtu_netns.sh` is kept. Usage,
  exit codes and the table of what each changes: [tools/env/README.md](../../../tools/env/README.md).
- Held by `python3 tests/env/test_env_scripts.py` (gate step "owner-run scripts"): `bash -n` and `shellcheck` (a
  loud skip where it is not installed: it is not on this host, so the scripts were never shellchecked), a dry-run
  listing per scenario (`ls tests/env/golden`) compared with `tests/env/golden/` and with the exact commands the parameters must give (loss, delay, rate,
  MTU, offloads, buffers, restore from the recorded state), every `check` against canned `ip`/`tc`/`ethtool`/`sysctl`
  output and a fake `/sys` (holds 0, differs 1, unreadable 3, usage 2; tolerances pinned by cases just inside and
  outside), and the assertion that no show, check or dry-run reaches a command that changes anything.
- `loopback.sh check` on this host, as it is: lo MTU 65536 ok, root qdisc `noqueue` (no netem) ok, AC online ok,
  governor `powersave` and platform profile `balanced` fail (exit 1): the profile is the owner's to set.

### What the owner runs, and what to expect

The cycle is in [tools/env/README.md](../../../tools/env/README.md), "The owner's cycle": review the `--dry-run`
listings, then `up`, `show`, `check`, `down` of `netns.sh`, `offload.sh`, `netem.sh` (a uniform/duplicate/reorder/rate
row and a burst-loss row, whose `tc` text is the one thing the canned state cannot confirm), `sysctl.sh`, and
`sudo tools/env/mtu_netns.sh run`, all into `/tmp/env-cycle.log`. Expected exits: `loopback.sh check` 1 until the
profile is `performance`; `netns.sh check` 1 before `up` and after `down`, 0 between; each `check` with the
parameters of its `up` 0; the same `netem.sh check` with `--loss 2` after an `up` with `--loss 1` 1 (`FAIL: ...
loss is 1, expected 2`); `netem.sh check` with no parameters 0 after `down`; `mtu_netns.sh run` 0. The log is pasted
below by the owner; until then the stage is "written, awaiting run".

### Without root (what P4 uses until the cycle is confirmed)

| netem recipe | substitute | does not map |
| --- | --- | --- |
| loss P % uniform | `mdp_peer --drop-rate` on each peer; `tools/udp_shim.py --drop-fwd/--drop-rev` in front of any UDP peer (seeded, per direction) | loss on `tcp_framed` and `iperf2` |
| burst / Gilbert | `--script drop@FIRSTxCOUNT[/PERIOD]`, `--outage` (deterministic runs, not a random chain) | the Gilbert-Elliott chain |
| duplicate | `--dup-rate`, `--script dup@N/M` | the shim |
| reorder | `--reorder-rate` (random hold up to 5 ms), `--script delay@N/M+T` | the shim |
| delay | `--script delay@1/1+T` on data datagrams (resolution about a millisecond) | jitter, delay of confirmations, under a millisecond (O-069) |
| RTT on the path, rate limit, queue limit | none | all of it: rows needing them are "not run (environment not confirmed)" |

`tools/udp_shim.py` is loss only; the library's filter (`include/mdp/filter.h`) acts on what the peer sends.
