# P3-S2 — Environment scripts (netns, netem, offloads, CPU)

**Goal.** Controlled network and CPU conditions as scripts with `up`, `down`, `show`, `check` and `--dry-run`. **Written, never run by the agent** (host rules): the owner runs them.

## Work

1. `env/netns.sh`: two namespaces + veth pair (addresses, MTU 576/1500/9000/65536), optional bridge; `lo` variants documented (the host's `lo` had a netem qdisc earlier: `check` verifies it is absent or as configured).
2. `env/netem.sh`: loss (uniform/gilbert/burst), delay/jitter (RTT 0.1–50 ms via both directions), duplication, reordering, rate limit; parameters read back with `tc -s qdisc` in `check`.
3. `env/offload.sh`: `ethtool -K` GSO/TSO/GRO on/off with read-back; `env/sysctl.sh`: socket buffer limits (`rmem_max`, `wmem_max`, `udp_mem`), busy poll; each prints the current value first and the restore command.
4. `env/cpu.sh`: governor/turbo/SMT checks and the commands to set `performance`, CPU isolation hints (`isolcpus`/`taskset` sets), IRQ affinity notes; `check` fails when the governor is not the one the sweep demands.
5. Every script: `--dry-run` prints each command; idempotent `up`; `down` restores; shellcheck-clean (gate step if `shellcheck` exists, else a loud skip).
6. The owner-run log of one `up`/`show`/`check`/`down` cycle is pasted into the stage report by the owner or the agent after the owner runs it.

## Files in scope

`env/`, `tests/env/` (dry-run output golden files), docs for the owner (commands).

## Exit criteria

- Dry-run goldens reviewed; `check` modes are testable without root (they read state).
- Owner-run cycle confirmed (recorded), otherwise the stage stays "written, awaiting run".

## Sweeps after the last edit

Gate (dry-run goldens, shellcheck); no root commands executed by the agent.
