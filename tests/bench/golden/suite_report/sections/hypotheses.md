# Hypotheses

Label of every number: **orientation only, profile=balanced, governor=powersave**. Stage pages this section corresponds to: S9.

### hypotheses

Command: `python3 tools/bench/lib/suite_report.py hypotheses <DATA>/runs`. Output: [derived/hypotheses.md](../derived/hypotheses.md).

### Hypotheses: the evidence of the rows

Each hypothesis has a stated test and the rows that carry it. A row is `not run` when its sweep has no counted run in this directory; a hypothesis whose rows were not run is `not tested`. The verdict of a hypothesis is the rule's result over the rows that ran; the curated reading of the baseline build is in the annotations of this section. Command: `python3 tools/bench/lib/suite_report.py hypotheses <DATA>/runs`.

#### H1: a message-oriented transport beats a byte stream for some workload classes

Test: the library's median is above framed TCP's by more than the noise bound at some point of a workload class, in a request/response or a one-way row.

| row | what | evidence | against the test |
| --- | --- | --- | --- |
| `reqresp_outstanding_mtu9000` | class reqresp: unoptimized over `tcp_framed` at 4 points | ahead at 1 (256 1.38), within noise at 0, behind at 3; largest ratio 1.38 at 256 | ahead somewhere |
| `reqresp_size` | not run | | not tested |
| `reqresp_incast` | not run | | not tested |
| `msgsize_iops` | class iops: unoptimized over `tcp_framed` at 2 points | ahead at 0 (-), within noise at 0, behind at 2; largest ratio 0.67 at 64B | not ahead |
| `msgsize_bulk` | class bulk: unoptimized over `tcp_framed` at 1 points | ahead at 0 (-), within noise at 0, behind at 1; largest ratio 0.42 at 1MiB | not ahead |
| `blocksize_bulk` | not run | | not tested |

Rows the test needs that were not run: `reqresp_rtt`, `reqresp_loss_netns`, `loss_wide_netns`; their commands are in the not-run list.

**Verdict by the rule: ahead of framed TCP at some point in reqresp; not ahead in bulk, iops (classes tested: bulk, iops, reqresp).**

#### H2: cumulative ACK-of-ACK frees state at low overhead

Test: none stated by the suite: no row compares the mechanism with a counterfactual.

| row | what | evidence | against the test |
| --- | --- | --- | --- |
| `reqresp_outstanding_mtu9000` | the mechanism's cost in this row | present | not tested (no counterfactual) |
| `reqresp_incast` | the mechanism's cost in this row | not run | not tested (no counterfactual) |

**Verdict by the rule: not tested: the mechanism's cost is measured where the rows ran, there is no row without it.**

#### H3: separating reception from delivery controls retransmission and resources better

Test: the cost of the separate delivered confirmation (a probe that repeats it once) against the default, and the confirmation state a row holds; the benefit (resource control with and without) has no counterfactual row.

| row | what | evidence | against the test |
| --- | --- | --- | --- |
| `profile-oneway_cores4_delivered1` | profile job | not run | not tested |
| `profile-reqresp_open1024_delivered1` | profile job | not run | not tested |
| `reqresp_incast` | the pending confirmations the responder holds (`scaling.py --state`, `derived/scaling-state.md`) | not run | not tested |

**Verdict by the rule: not tested: the probe rows were not run.**

#### H4: no inter-message head-of-line blocking improves the tail

Test: with a large transfer beside the requests, the requests' rate stays within the noise bound and their median round trip within one histogram step (about 12 %) of the requests alone at the same loss.

| row | what | evidence | against the test |
| --- | --- | --- | --- |
| `reqresp_mixed_transfer_64mib` | not run | | not tested |
| `reqresp_mixed_loss` | not run | | not tested |
| `reqresp_loss` | not run | | not tested |
| `reqresp_hold_message` | not run | | not tested |

Rows the test needs that were not run: `reqresp_loss_netns`; their commands are in the not-run list.

**Verdict by the rule: not tested: no row ran.**

#### H5: a batch-oriented engine lowers CPU per message

Test: the batched raw datagram path (`udp_mmsg`, 32 a call) is above the unbatched one (`udp_raw`, one a call) in rate and below it in CPU per message, by more than the noise bound.

| row | what | evidence | against the test |
| --- | --- | --- | --- |
| `msgsize_iops` | batched over unbatched datagrams | no `udp_mmsg` and `udp_raw` numbers | not tested |

**Verdict by the rule: not tested: no row ran.**

#### H8: tuned kernel networking approaches kernel bypass for some workloads

Test: a kernel-bypass variant against the tuned kernel path. No such variant exists in the sweeps (kernel bypass is out of the PoC): only the kernel side's ceilings are measured.

| row | what | evidence | against the test |
| --- | --- | --- | --- |
| `msgsize_iops` | the kernel-path ceilings (medians of the primary metric) | udp_mmsg 1KiB 7.176e+05, 64B 9.009e+05; tcp_framed 1KiB 4.809e+05, 64B 5.954e+05 | ceilings only: no bypass row |
| `msgsize_bulk` | the kernel-path ceilings (medians of the primary metric) | udp_mmsg 1MiB 0.6883; tcp_framed 1MiB 1.857 | ceilings only: no bypass row |

**Verdict by the rule: not tested: only the kernel side's ceilings are measured, there is no kernel-bypass row.**
