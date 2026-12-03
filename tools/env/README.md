# tools/env: controlled network and CPU conditions

Scripts for the owner to run (most need root). The agent writes them and only ever runs them with
`--dry-run` (which prints every command and executes none) and the read-only `show` / `check` modes.
The held claims: `python3 tests/env/test_env_scripts.py` (part of the gate) lints every script
(`bash -n`, `shellcheck` when installed), compares each script's `--dry-run` listing for a set of
parameters with reviewed files in `tests/env/golden/` and with the exact commands the parameters must
give (loss, delay, rate, MTU, offloads, buffers), runs every `check` against canned state (exit 0 holds,
1 differs, 3 unreadable, 2 usage) and demands that nothing but reads reaches the tools.

| Script | Changes | `up` | `check` |
| --- | --- | --- | --- |
| `netns.sh` | namespaces `mdp-a` (10.78.0.1/24, `mdp-a0`) and `mdp-b` (10.78.0.2/24, `mdp-b0`), a veth pair, `--mtu` (68..65535), `--bridge` (third namespace `mdp-sw`) | creates, or sets address/MTU/link state again | namespaces, addresses, MTU, link state (needs root to enter a namespace) |
| `netem.sh` | `tc netem` on the egress of both ends (`--on pair`, `a`, `b`, `lo`, `NS:DEV`): `--loss`, `--gilbert`, `--gemodel`, `--burst-loss`, `--delay`, `--rtt`, `--duplicate`, `--reorder`, `--rate`, `--limit` | `tc qdisc replace` | reads `tc -s qdisc show` back and compares every parameter; with no parameter it demands no netem qdisc |
| `offload.sh` | `ethtool -K` gso, tso, gro, lro, udp-gso (`--all on\|off`, `--set F=V`) | records the first values, sets | `ethtool -k` read-back; a `[fixed]` feature that is not the asked value differs |
| `sysctl.sh` | `net.core.rmem_max`, `wmem_max`, defaults, `net.ipv4.udp_mem`, busy poll, any key (`--set`) | records the first values, `sysctl -w` | `sysctl -n` against the asked value |
| `cpu.sh` | nothing, ever: `up` and `down` print the commands the owner runs (governor, platform profile, turbo, SMT, isolation, IRQ notes) | prints | governor of every online CPU, platform profile, AC, and when given turbo, SMT, isolated set, pinned CPUs online, distinct and not siblings |
| `loopback.sh` | nothing: `show` and `check` for the loopback environment without root: lo MTU, root qdisc (a leftover netem fails), offloads (information), then `cpu.sh check` | nothing to do | as left |
| `mtu_netns.sh` | a veth pair at MTU 1500 and the three MTU experiments (`run`) | | |

Every script takes `--dry-run`, `--allow-unavailable` (a part that cannot be read, `unavailable
(reason)`, otherwise exits 3) and prints commands with a leading `+` as it runs them; lines starting `#`
are notes. `up` is idempotent, `down` restores (what `up` recorded is in `$MDP_ENV_STATE`, default
`/run/mdp-env`, a tmpfs: after a reboot there is nothing to restore). The commands of each script are
built in one function (`netem_args`, `netns.sh up`, `up_one`) and run through `x` of `lib.sh`, which
prints and runs the same words: the listing and the run cannot differ.

Impairments act on what the device is handed. With GSO/TSO on, netem sees super-packets; turn them off
(`offload.sh --all off`) when loss per datagram matters. `--rtt T` applies `T/2` on each end, so use it
on `pair` or `lo`. `veth` takes at most 65535 as MTU (`netns.sh` refuses 65536, the loopback's).

## Sweep checks the runner calls

```
tools/env/loopback.sh check                          # lo rows: MTU 65536, no netem, performance, AC
tools/env/netns.sh --mtu 1500 check                  # veth rows
tools/env/netem.sh --rtt 10ms --loss 1 check         # one impairment row (the parameters of `up`)
tools/env/netem.sh check                             # a clean-path row: no netem qdisc anywhere
tools/env/offload.sh --all off check
tools/env/sysctl.sh --buffers 33554432 check
tools/env/cpu.sh --isolated 2-3 --sender-cpu 2 --receiver-cpu 4 check
```

A row whose check exits non-zero is not run (exit 3 means the state could not be read: also not run,
unless the row says it does not need that part).

## The owner's cycle (up, show, check, down)

One cycle, logged, to confirm what the agent could not run. Review first (nothing changes):

```
tools/env/netns.sh --dry-run up
tools/env/netem.sh --dry-run --rtt 10ms --loss 1 --duplicate 0.5 --reorder 5:50 --rate 100mbit up
tools/env/netem.sh --dry-run --burst-loss 5:4 up
tools/env/offload.sh --dry-run --all off up
tools/env/sysctl.sh --dry-run --buffers 33554432 up
tools/env/cpu.sh --dry-run --sender-cpu 2 --receiver-cpu 4 up
```

Then, in the repository root (the log is `/tmp/env-cycle.log`):

```
{
tools/env/loopback.sh check; echo "exit $?"          # expected 1 while the profile is not performance
tools/env/netns.sh check; echo "exit $?"             # expected 1: the namespaces are absent
sudo tools/env/netns.sh --mtu 1500 up
sudo tools/env/netns.sh --mtu 1500 show
sudo tools/env/netns.sh --mtu 1500 check; echo "exit $?"          # expected 0, MTU 1500 on both ends
sudo tools/env/offload.sh --all off up
sudo tools/env/offload.sh --all off check; echo "exit $?"         # expected 0 (a [fixed] feature fails, and is named)
sudo tools/env/netem.sh --rtt 10ms --loss 1 --duplicate 0.5 --reorder 5:50 --rate 100mbit up
sudo tools/env/netem.sh --rtt 10ms --loss 1 --duplicate 0.5 --reorder 5:50 --rate 100mbit check; echo "exit $?"   # expected 0
sudo tools/env/netem.sh --rtt 10ms --loss 2 --duplicate 0.5 --reorder 5:50 --rate 100mbit check; echo "exit $?"   # expected 1: loss is 1, expected 2
sudo ip netns exec mdp-a tc -s qdisc show dev mdp-a0
sudo ip netns exec mdp-a ping -c 3 -i 0.2 10.78.0.2                # a round trip near 10 ms
sudo tools/env/netem.sh --burst-loss 5:4 up
sudo tools/env/netem.sh --burst-loss 5:4 check; echo "exit $?"    # expected 0: the gemodel line parses
sudo ip netns exec mdp-a tc qdisc show dev mdp-a0                  # the exact gemodel text tc prints
sudo tools/env/netem.sh down
sudo tools/env/netem.sh check; echo "exit $?"                      # expected 0: clean path
sudo tools/env/sysctl.sh --buffers 33554432 up
sudo tools/env/sysctl.sh --buffers 33554432 check; echo "exit $?" # expected 0
sudo tools/env/sysctl.sh down
sudo tools/env/offload.sh down
sudo tools/env/netns.sh down
tools/env/netns.sh check; echo "exit $?"                           # expected 1: absent again
sudo tools/env/mtu_netns.sh run; echo "exit $?"                    # expected 0, every line ok:
} 2>&1 | tee /tmp/env-cycle.log
```

Paste the log into the stage notes. What the first real run can show that the canned state cannot is the
exact text of `tc` and `ethtool`; if a `check` reports `FAIL` for a parameter that is as configured, the
text `tc -s qdisc show` printed is the bug report: the parser is `netem_parse` in `netem.sh`.

## Without root

| netem recipe | without root | does not map |
| --- | --- | --- |
| `--loss P` (uniform) | `mdp_peer --drop-rate P/100` on each peer (the filter acts on what the peer sends), or `tools/udp_shim.py --drop-fwd/--drop-rev P/100` in front of any UDP peer; both seeded | loss on a TCP baseline |
| `--burst-loss`, `--gilbert`, `--gemodel` | `--script drop@FIRSTxCOUNT[/PERIOD]` (a run of COUNT lost every PERIOD data datagrams), `--outage` | the random Gilbert-Elliott chain |
| `--duplicate P` | `--dup-rate P/100`, `--script dup@N/M` | the shim has no duplication |
| `--reorder P` | `--reorder-rate P/100` (held back by a random time up to 5 ms), `--script delay@N/M+T` | reordering on the shim |
| `--delay T` | `--script delay@1/1+T` holds every data datagram by T (a loop round of about a millisecond is its resolution) | jitter; a delay that also holds confirmations; delays under a millisecond |
| `--rtt T` | none: the script delays data only and confirmations stay fast | the round trip of a path |
| `--rate R` | none | a rate limit and its queueing |
| `--limit` | none | the queue |

The loopback environment itself is `loopback.sh check`. The baselines `tcp_framed` and `iperf2` take
loss, delay and rate only from netem.
