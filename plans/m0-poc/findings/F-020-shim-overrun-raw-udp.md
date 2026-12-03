# F-020 — raw UDP through the loss shim fails by timeout (`loss_wide_shim`)

**Kind:** design limit of a sweep (the benchmark process, not the library; loud, no wrong number). **Status:** confirmed
(`tools/witnesses/F-020`), open: parked for the owner, found by P3-S6 (after F-019 let the shim start).

The rows of `loss_wide_shim` with `udp_mmsg` and `udp_raw` send raw UDP without pacing through `tools/udp_shim.py`, a one-thread
Python forwarder. The sender hands the kernel several million datagrams in the 10 s of the run; the shim forwards about 30 thousand
a second and drops the rest in its own socket buffer, and it is still forwarding when its `--duration` (the run's plus 30 s)
ends. The receiver waits for the end of its sources, which the overrun shim delays, and gives up 30 s after its last datagram
(`--drain-timeout`): after the runner's limit (duration plus `--grace` 60 s). Observed on this host, one run at loss 5 %, 10 s:

```
$ tools/witnesses/F-020/run.sh
FAILED: timeout after 70 s
```
(shim: 2854530 datagrams received, 142571 dropped = 4.99 %; the sender sent 4486362; the receiver's log: `1774415 messages missing;
... the drain did not complete; fewer sources than expected announced their end`.) The MDP variants of the same file pass (the
library's windows pace its sender; a validation run of one-way 1 KiB MDP messages through the shim completes).

The MDP variant is not immune to the same end: the shim lives `duration + 30 s` and the peers' drain is 30 s, so a run whose drain
uses all of it loses the end of the run to the shim's exit. In the validation's one-way 1 KiB runs through the shim at 20 % loss, one of the two runs
failed so in each of two takes (`FAILED: timeout after 64 s ... still running: resp`; the sender's log: `1 messages still outstanding after the
drain`; shim: 100192 datagrams received going forward, 19924 dropped); the others completed.

**Not fixed.** The way out is a design choice for the sweep: pace the raw senders (`offered_load` as a percentage of a calibrated
maximum, which has to be calibrated through the shim, not around it), or a runner limit that follows the drain. It is parked here and
in the roadmap, not decided by the harness validation. The validation of the shim's loss read-back uses the MDP variant
(`tools/bench/validate/sweeps/validate_loss_shim.toml`).
