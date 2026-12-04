# P3-S6 — Validation of the harness: report

**Orientation only.** Every number below was taken on this laptop on the `balanced` platform profile (AC on, governor `powersave`, an
Intel Core i9-14900HX with 32 logical CPUs): `ORIENTATION ONLY, profile=balanced, ac=on` is printed by each check. None is a result
(the benchmark rules of `CLAUDE.md`); the checks are run again on the designated host before P4 takes any bound from them (O-091). The
raw runs are in `runs/validate/` (git-ignored); the text of each check below is its standard output.

Re-take, from a clean tree (the runs of a dirty tree are flagged by the runner and left out by the report, so the script refuses one):

```
python3 tools/bench/validate/validate.py all            # a quarter of an hour; or one check by name: calibrate loss placement warmup repro noise netem
python3 tests/bench/test_validate.py                    # the deterministic part (the gate step), no clock
```

Two kinds of check. **The gate step** (`tests/bench/test_validate.py`, registered in `run_tests.sh`) holds what does not read a clock:
the binomial bound and the exact tail it costs, the loss shim's drop counts for seeds 1 to 5 at 1, 5 and 20 % (pinned, each within the
bound), the netem read-back's dry-run listing (golden `tests/bench/golden/netem_readback_dry_run.txt`), its parser and verdicts on canned
`tc -s qdisc` text, the stub of known cost (its wrapper, the pid kept by `exec`), the recovered-cost arithmetic on known numbers, the
`/proc` observer against the collectors on a stopped process (equal to the tick), and core placement through the real runner with a
stand-in peer (an escaped process is reported by the observer and flagged `placement` by the runner). **The by-name runs**
(`validate.py`) read the clock (a rate, a CPU time per request, a rerun) and are never in the gate (F-016); their output follows.

| Check | Question | Verdict | Where |
| --- | --- | --- | --- |
| 1 calibrate | the runner and the collectors recover a configured cost per request; collectors' CPU equals `/proc` read independently | **pass** (error at most 5.8 % of 100 us, 0.8 to 2.9 % at 300 us; CPU equal to the tick) | below |
| 2 loss, no root | library filter and `udp_shim` at 1, 5, 20 % read back as configured within a binomial bound, through the runner; the report's throughput kept agrees | **pass** (library: 18 of 18 peer counts within 5 sd; shim: 10 of 10, and exactly what the seed gives); 1 of 8 shim runs did not finish (F-020) | below |
| 2 netem, root | netem loss reads back as configured | **written, dry run only, owner-run pending** (O-067, O-089) | below |
| 3 placement | processes allowed exactly the CPU budget, threads only seen on it; runs that cannot be placed are flagged | **pass** | below |
| 4 warm-up | removal changes the number only when the system is not in steady state | **pass** (the ramp seen without warm-up, 6406 against a known 6422 req/s) | below |
| 5 repro | two invocations agree within the stated spread: an iops sweep and a loss row; noise floor | **agree in the take below (8 of 8 points by `run.py --compare`); one point failed in an earlier take (16.9 % against 10 %) and its nine repeats range 21 %** (F-022: the system's noise, not the harness's); the `unoptimized` iops rows are left out of the report by F-021 | below |

**Found on the way** (filed first, each with a witness in `tools/witnesses/`): [F-019](../findings/F-019-shim-duration-unit.md) every
sweep with the loss shim failed at the start of each run (the plan passed `--duration 34s`, the shim reads seconds): **fixed**, the
plans' shim command lines are now read by the shim's own parser in the gate; [F-020](../findings/F-020-shim-overrun-raw-udp.md) the raw
UDP rows of `loss_wide_shim` fail by timeout (an unpaced sender overruns the Python shim): open, owner (O-090);
[F-021](../findings/F-021-oneway-flood-memory.md) the receiver of a one-way 64 B flood failed `bounded_memory` after about 4 s, so the
`unoptimized` rows of the iops sweeps were complete but left out of every median: **fixed** afterwards (the verdict's bound did not
know the library's confirmation entries, O-092, O-094); the tables below were taken before the fix;
[F-022](../findings/F-022-oneway-library-noise.md) the noisy point: open, understood in part (O-093).

## 1. Calibration with a responder of known cost

The stub is the real `tcp_framed` whose responder spends W ns of its thread's CPU clock on every request before it answers
(`--work-ns`, O-087); it counts what its clock says it spent, S (a little above W: one clock read), and writes it into its record. The
runner starts it pinned, with the collectors attached, like any variant (`run.py --bench-dir` points at a generated wrapper). The known
answer is S. Bounds, set before the runs (O-088): the added cost per request recovered within 10 % of S, by the CPU of every process per
request (the report's metric) and by 1 / rate; CPU of a process by two `/proc` readers within one tick; the peer's `getrusage` against
the scheduler's run time within two ticks; the report's CPU per request against the observer's within 0.5 %. (The first full run of the
check set the peer-against-scheduler bound at one tick and found 10.1 ms: the peer reads its CPU before it writes its output files and
the observer after; the bound was corrected to two ticks, and the run below is the one after.)

```
$ tools/bench/validate/validate.py calibrate
ORIENTATION ONLY, profile=balanced, ac=on: numbers are not results

Known answer: the responder of tools/bench/tcp_framed spends W ns of the thread's CPU clock on every request before it
answers (--work-ns). It counts what its own clock says it spent (work_spent_ns / work_requests = S, a little above W:
one clock read). The harness must recover S: from CPU per request (all processes, the report's metric) and from the rate.
Stated bound: within 10 % of S (the sweep's own spread limit); the CPU of a process read from /proc by the collectors,
(utime + stime, whole clock ticks of 10 ms), by the observer of this script, differ by at most 1 tick per process; the peer's own
getrusage against the scheduler's run time in ns (summed over the threads, read by the observer) and ticks against that time by at
most 2 ticks (utime and stime are each cut to a whole tick; the peer reads its CPU before it writes its output files); the report's
CPU per request against the observer's by at most 0.5 %.

$ tools/bench/run.py tools/bench/validate/sweeps/validate_known_cost.toml --runs-dir runs/validate/calibrate/w0 --bench-dir runs/validate/calibrate/stub-0    # exit 0, 41 s
PASS: W=0 ns: 6 runs (2 points x 3 repeats) counted, 6 did
$ tools/bench/run.py tools/bench/validate/sweeps/validate_known_cost.toml --runs-dir runs/validate/calibrate/w100000 --bench-dir runs/validate/calibrate/stub-100000    # exit 0, 41 s
PASS: W=100000 ns: 6 runs (2 points x 3 repeats) counted, 6 did
$ tools/bench/run.py tools/bench/validate/sweeps/validate_known_cost.toml --runs-dir runs/validate/calibrate/w400000 --bench-dir runs/validate/calibrate/stub-400000    # exit 0, 41 s
PASS: W=400000 ns: 6 runs (2 points x 3 repeats) counted, 6 did

Per point (medians of 3 repeats):
W ns    outst.  S ns/req  cpu ns/req  spread  req/s  spread  1/rate ns
0            8         0       16809    2.3%  82373    6.9%      12140
0           64         0       15838    0.5%  93814    0.5%      10659
100000       8    100091      122663    0.3%   8045    0.9%     124302
100000      64    100135      117449    0.0%   8852    0.1%     112964
400000       8    400133      426687    0.1%   2309    0.2%     432999
400000      64    400095      419914    0.0%   2420    0.4%     413267

Recovered cost (S = what the stub's clock says it spent per request):
outst.              W ns      measured by  known ns  recovered ns  error  bound 10%
8            0 -> 100000  CPU per request    100091        105854  +5.8%     within
8       100000 -> 400000  CPU per request    300042        304024  +1.3%     within
8            0 -> 400000  CPU per request    400133        409878  +2.4%     within
8       100000 -> 400000         1 / rate    300042        308697  +2.9%     within
64           0 -> 100000  CPU per request    100135        101611  +1.5%     within
64      100000 -> 400000  CPU per request    299960        302465  +0.8%     within
64           0 -> 400000  CPU per request    400095        404076  +1.0%     within
64      100000 -> 400000         1 / rate    299960        300303  +0.1%     within
(The rate is read between the two non-zero costs only: with W = 0 the responder is not the bottleneck, and 1/rate is then the
cost of whichever process is.)
PASS: the cost per request is recovered within 10 % of the configured one, by CPU and by rate, at both queue depths

CPU of every process: the collectors' last /proc sample, the peer's own getrusage, and an observer of this script reading /proc
by itself (utime + stime in ticks; the scheduler's run time summed over the threads in ns):
W ns                                 run  proc  collectors s  peer s  /proc s  sched s  coll ns/msg  /proc ns/msg
0     tcp_framed.outstanding=64.r1.50454  resp         3.690   3.692     3.69   3.6928         7907          7907
0     tcp_framed.outstanding=64.r1.50454   req         3.690   3.699     3.69   3.6991         3954          3954
0     tcp_framed.outstanding=64.r2.7b7a4  resp         3.690   3.701     3.69   3.7019         7874          7874
0     tcp_framed.outstanding=64.r2.7b7a4   req         3.700   3.710     3.70   3.7102         3948          3948
0     tcp_framed.outstanding=64.r3.d0a00  resp         3.720   3.725     3.72   3.7253         7927          7927
0     tcp_framed.outstanding=64.r3.d0a00   req         3.720   3.734     3.72   3.7347         3964          3964
0     tcp_framed.outstanding=8.r1.39b4ba  resp         3.170   3.177     3.17   3.1778         8254          8254
0     tcp_framed.outstanding=8.r1.39b4ba   req         3.140   3.146     3.14   3.1462         4088          4088
... (36 processes in all; the rest in the runs' folders)
PASS: the observer saw every process (0 not seen)
PASS: collectors' CPU equals /proc read independently: the largest difference 0.000 s (bound 0.010 s); per message identical
PASS: the peer's own CPU (getrusage, read before it writes its output files) equals the scheduler's run time read later: the largest difference 0.0009 s (bound 0.020 s)
PASS: utime + stime of /proc is within two ticks of the scheduler's run time: the largest difference 0.018 s (bound 0.020 s)
PASS: the work the stub says it spent never exceeds the CPU the scheduler gave the responder (work_spent_ns <= run time)
PASS: the report's CPU per request equals the observer's (the scheduler's run time of every process over requests sent): the largest difference 0.03 % (bound 0.5 %)
```

Read: the cost is recovered to a few percent. The largest error (+5.8 %) is the step from 0 to 100 us at 8 requests open, where the
requester's own cost per request also changes (fewer requests are batched when the responder is slow); between two non-zero costs, where
the responder is the bottleneck, the error is 0.1 to 2.9 %. The rate gives the same cost as the CPU does. The CPU of a process read by the
collectors, by the peer, and by the observer agree to the tick.

## 2. Loss reads back as configured

**Without root (run here).** The library's filter (`--drop-rate` on each peer, `loss_via = library`) and `tools/udp_shim.py`
(`loss_via = shim`), 1, 5 and 20 %, through the runner. Bound (O-088): the dropped fraction of N packets within 5 standard deviations of
the binomial, \(|k/N - p| \le 5\sqrt{p(1-p)/N}\); an exact filter fails one check with probability about \(6\cdot 10^{-7}\). The library's
counters (`filter_tx_dropped` over `tx_decided_packets`) are seeded but the number of packets they see depends on the run, so it is a
bound; the shim's two directions draw from `seed` and `seed + 1` one number per packet, so its dropped count is also an exact
known answer, replayed with `decide_drops(seed, p, N)` from the number of packets it received (it matched in every direction of every
run). The report's `loss` plot (throughput kept, percent of the lowest-loss point's median) is compared with the same figure computed by
hand from the raw runs. MDP stands in for the shim rows (the raw UDP rows do not finish, F-020); one of the eight runs did not finish
for the same reason (below); the runs that are not in the report's numbers say why (`bounded_memory`, F-021: the shim's counters do not
depend on the verdict, so every complete run is read).

```
$ tools/bench/validate/validate.py loss
ORIENTATION ONLY, profile=balanced, ac=on: numbers are not results

Bound: the dropped fraction of N packets is within 5 standard deviations of the configured p, |k/N - p| <= 5 sqrt(p(1-p)/N);
a filter that is exactly p fails one such check with probability about 6e-7 (the exact binomial tail at the smallest N is printed).

$ tools/bench/run.py tools/bench/validate/sweeps/validate_loss_library.toml --runs-dir runs/validate/loss/library     # exit 0, 124 s
PASS: library filter: 12 runs (4 loss values x 3 repeats) counted, 12 did
Library filter (--drop-rate on each peer; counters of the summary: filter_tx_dropped over tx_decided_packets):
loss  repeat  peer  N decided  dropped  read back               bound
1%         1  resp      53218      529     0.994%    0.784% .. 1.216%  within
1%         1   req      53196      529     0.994%    0.784% .. 1.216%  within
1%         2  resp      53127      529     0.996%    0.784% .. 1.216%  within
1%         2   req      53878      543     1.008%    0.786% .. 1.214%  within
1%         3  resp      53536      534     0.997%    0.785% .. 1.215%  within
1%         3   req      53710      512     0.953%    0.785% .. 1.215%  within
5%         1  resp      17221      858     4.982%    4.170% .. 5.830%  within
5%         1   req      17294      860     4.973%    4.171% .. 5.829%  within
5%         2  resp      17060      849     4.977%    4.166% .. 5.834%  within
5%         2   req      17292      871     5.037%    4.171% .. 5.829%  within
5%         3  resp      17426      865     4.964%    4.174% .. 5.826%  within
5%         3   req      17591      883     5.020%    4.178% .. 5.822%  within
20%        1  resp       5294     1040    19.645%  17.251% .. 22.749%  within
20%        1   req       5251     1030    19.615%  17.240% .. 22.760%  within
20%        2  resp       6804     1357    19.944%  17.575% .. 22.425%  within
20%        2   req       5708     1132    19.832%  17.353% .. 22.647%  within
20%        3  resp       6810     1359    19.956%  17.576% .. 22.424%  within
20%        3   req       6217     1208    19.431%  17.463% .. 22.537%  within
PASS: every peer of every run read back its configured loss within 5 sd, with no filter drop at loss 0 and none on receive
exact tail at the smallest N (5251, p=0.2): P(|X - Np| > 5 sd) = 5.89e-07
pooled at 1%: 3176 of 320665 = 0.9904% (bound 0.9121% .. 1.0879%)
pooled at 5%: 5186 of 103884 = 4.9921% (bound 4.6619% .. 5.3381%)
pooled at 20%: 7126 of 36084 = 19.7484% (bound 18.9471% .. 21.0529%)
$ report.py runs/validate/loss/library --out runs/validate/loss/report-library --orientation    # exit 0
validate_loss_library              class reqresp  4 points; runs: 12 used, 0 excluded, 0 not run, 0 damaged; ORIENTATION ONLY
wrote 15 files under runs/validate/loss/report-library

loss  kept, by hand from the runs  kept, the report's plot
0%                        100.00%                  100.00%
1%                         34.44%                   34.44%
5%                          8.40%                    8.40%
20%                         1.49%                    1.49%
PASS: the report's throughput kept under loss equals the median of each point over the median of the lowest-loss point, recomputed from the raw runs
(observation, not a check: kept falls with loss: yes)

$ tools/bench/run.py tools/bench/validate/sweeps/validate_loss_shim.toml --runs-dir runs/validate/loss/shim --only repeat=1,2    # exit 1, 262 s
PASS: shim: every loss value has a complete run (7 of 8 complete; the others below)
  unoptimized.loss=0.0.r1.794b1d15f5: not in the report's numbers: verdict_failed: bounded_memory
  unoptimized.loss=0.0.r2.2a22f17554: not in the report's numbers: verdict_failed: bounded_memory
  unoptimized.loss=1.0.r2.9e5a07fdc5: not in the report's numbers: verdict_failed: bounded_memory
  unoptimized.loss=20.0.r1.e49ecbb86: failed: timeout after 64 s (duration, drain and grace): still running: resp
Shim (tools/udp_shim.py, one-way 1 KiB messages of the library; the shim's own counters in the run's shim.log):
loss  repeat  dir  N received  dropped  read back               bound          replayed from seed
1%         1  fwd      327681     3241     0.989%    0.913% .. 1.087%  within                3241  =
1%         1  rev       23889      245     1.026%    0.678% .. 1.322%  within                 245  =
1%         2  fwd      493105     4958     1.005%    0.929% .. 1.071%  within                4958  =
1%         2  rev       34667      375     1.082%    0.733% .. 1.267%  within                 375  =
5%         1  fwd      247462    12303     4.972%    4.781% .. 5.219%  within               12303  =
5%         1  rev       19494      980     5.027%    4.220% .. 5.780%  within                 980  =
5%         2  fwd      184428     9275     5.029%    4.746% .. 5.254%  within                9275  =
5%         2  rev       16226      808     4.980%    4.145% .. 5.855%  within                 808  =
20%        2  fwd       94487    18816    19.914%  19.349% .. 20.651%  within               18816  =
20%        2  rev       12596     2435    19.332%  18.218% .. 21.782%  within                2435  =
PASS: the shim's dropped fraction in each direction read back its configured loss within 5 sd
PASS: the shim's dropped count is exactly what its seed gives for N packets (decide_drops(seed, p, N)): a known answer, not a statistic
```

**With root (owner).** `tools/bench/validate/netem_readback.py` reads `tc -s qdisc show dev mdp-a0` before and after 200000 paced
datagrams for each configured loss and judges `dropped / (sent + dropped)` of the counters' difference and the receiver's missing messages
against the configured loss by the same bound (netem's draws are not seeded here: a statistic, 5 sd). It needs the namespaces of
`tools/env/netns.sh up` (O-067) and brings netem up and down itself. Its dry run is below and is held by the gate against a golden file;
no command was run:

```
$ tools/bench/validate/netem_readback.py --dry-run
ORIENTATION ONLY, profile=balanced, ac=on: numbers are not results

# the namespaces must be up (tools/env/netns.sh up); the pair is clean at the end (netem.sh down)
+ tools/env/netns.sh check
# --- configured loss 1 %, 200000 datagrams at 40000 msg/s
+ tools/env/netem.sh --on a --loss 1 up
+ tools/env/netem.sh --on a --loss 1 check
+ ip netns exec mdp-a tc -s qdisc show dev mdp-a0    # read
+ ip netns exec mdp-b build/bench-release/tools/bench/udp_mmsg --listen 10.78.0.2:19600 --expect-sources 1 --profile iops --size 1KiB --chunk 1024 --batch 1 --pattern uni --quiet --json /tmp/netem_readback_DIR/rx0.json &
+ ip netns exec mdp-a build/bench-release/tools/bench/udp_mmsg --listen 10.78.0.1:0 --dest 10.78.0.2:19600 --profile iops --size 1KiB --chunk 1024 --batch 1 --pattern uni --quiet --count 200000 --rate 40000 --json /tmp/netem_readback_DIR/tx0.json
+ ip netns exec mdp-a tc -s qdisc show dev mdp-a0    # read
# verdicts (bound 5 standard deviations of the binomial):
#   qdisc:    dropped / (sent + dropped) of the counters' difference, against 1 %
#   receiver: 1 - verified / sent of the pair's summaries (/tmp/netem_readback_DIR/tx0.json, /tmp/netem_readback_DIR/rx0.json), against 1 %
# --- configured loss 5 %, 200000 datagrams at 40000 msg/s
+ tools/env/netem.sh --on a --loss 5 up
+ tools/env/netem.sh --on a --loss 5 check
+ ip netns exec mdp-a tc -s qdisc show dev mdp-a0    # read
+ ip netns exec mdp-b build/bench-release/tools/bench/udp_mmsg --listen 10.78.0.2:19601 --expect-sources 1 --profile iops --size 1KiB --chunk 1024 --batch 1 --pattern uni --quiet --json /tmp/netem_readback_DIR/rx1.json &
+ ip netns exec mdp-a build/bench-release/tools/bench/udp_mmsg --listen 10.78.0.1:0 --dest 10.78.0.2:19601 --profile iops --size 1KiB --chunk 1024 --batch 1 --pattern uni --quiet --count 200000 --rate 40000 --json /tmp/netem_readback_DIR/tx1.json
+ ip netns exec mdp-a tc -s qdisc show dev mdp-a0    # read
# verdicts (bound 5 standard deviations of the binomial):
#   qdisc:    dropped / (sent + dropped) of the counters' difference, against 5 %
#   receiver: 1 - verified / sent of the pair's summaries (/tmp/netem_readback_DIR/tx1.json, /tmp/netem_readback_DIR/rx1.json), against 5 %
# --- configured loss 20 %, 200000 datagrams at 40000 msg/s
+ tools/env/netem.sh --on a --loss 20 up
+ tools/env/netem.sh --on a --loss 20 check
+ ip netns exec mdp-a tc -s qdisc show dev mdp-a0    # read
+ ip netns exec mdp-b build/bench-release/tools/bench/udp_mmsg --listen 10.78.0.2:19602 --expect-sources 1 --profile iops --size 1KiB --chunk 1024 --batch 1 --pattern uni --quiet --json /tmp/netem_readback_DIR/rx2.json &
+ ip netns exec mdp-a build/bench-release/tools/bench/udp_mmsg --listen 10.78.0.1:0 --dest 10.78.0.2:19602 --profile iops --size 1KiB --chunk 1024 --batch 1 --pattern uni --quiet --count 200000 --rate 40000 --json /tmp/netem_readback_DIR/tx2.json
+ ip netns exec mdp-a tc -s qdisc show dev mdp-a0    # read
# verdicts (bound 5 standard deviations of the binomial):
#   qdisc:    dropped / (sent + dropped) of the counters' difference, against 20 %
#   receiver: 1 - verified / sent of the pair's summaries (/tmp/netem_readback_DIR/tx2.json, /tmp/netem_readback_DIR/rx2.json), against 20 %
+ tools/env/netem.sh --on a down
PASS: the dry run lists the commands and changes nothing (exit 0)
(owner-run, root: pending, O-067; this check is not run here)
```

The owner runs, as root, after `tools/env/netns.sh up`: `sudo python3 tools/bench/validate/netem_readback.py` (pasting its output over
this section), and `tools/env/netns.sh down` afterwards.

## 3. Core placement from /proc

An observer of the script reads, apart from the runner and the collectors, the `Cpus_allowed_list` of each process, the processor field
of each of its threads (`/proc/PID/task/TID/stat`, every 20 ms) and the runner's own mask while a run's processes are alive: every process
is allowed exactly the budget (`cores` CPUs, one hardware thread per physical core), every thread was only ever seen on it, no two of its
CPUs are siblings, the runner is outside it, and the runner's own reading (`bench.placement`) agrees. A run that cannot be placed is
refused with its reason and starts nothing. A process that escapes its pinning is flagged by the runner (`placement`) and reported by
the observer: held in the gate with a stand-in peer, since a real program does not misbehave on demand. The processor field is where a thread
was at the sample, so a short excursion could be missed; the mask is what the kernel enforces.

```
$ tools/bench/validate/validate.py placement
ORIENTATION ONLY, profile=balanced, ac=on: numbers are not results

The processes of a run are pinned by `taskset` to the sweep's CPU budget (`cores`). From /proc, by an observer of this script:
every process's Cpus_allowed_list is the budget, every thread was seen on a CPU of the budget, the budget has `cores` CPUs,
no two of them are hardware-thread siblings, and the runner itself is outside it.

$ tools/bench/run.py tools/bench/validate/sweeps/validate_known_cost.toml --runs-dir runs/validate/placement/validate_known_cost --only variant=tcp_framed --only value=8 --only repeat=1    # exit 0, 7 s
PASS: tcp_framed (one thread): one run complete (counted)
tcp_framed (one thread): budget 2,4,6,8 (cores = 4); runner's own CPUs 16
process  Cpus_allowed_list  CPUs seen  threads  thread names  samples
req                2,4,6,8    2,4,6,8        1    tcp_framed      221
resp               2,4,6,8    2,4,6,8        1    tcp_framed      222
PASS: tcp_framed (one thread): the observer found both processes
PASS: tcp_framed (one thread): every process is allowed exactly the budget 2,4,6,8 and was only ever seen on its CPUs; the budget has 4 CPUs, no two of them siblings; the runner is outside it
PASS: tcp_framed (one thread): the runner's own reading of /proc (bench.placement) agrees
PASS: tcp_framed (one thread): no placement flag
$ tools/bench/run.py tools/bench/validate/sweeps/validate_loss_library.toml --runs-dir runs/validate/placement/validate_loss_library --only value=0 --only repeat=1    # exit 0, 6 s
PASS: mdp_peer (library threads): one run complete (counted)
mdp_peer (library threads): budget 2,4,6,8 (cores = 4); runner's own CPUs 16
process  Cpus_allowed_list  CPUs seen  threads                                          thread names  samples
req                2,4,6,8    2,4,6,8        6  mdp-recv,mdp-send,mdp_peer,peer-evt,peer-gen,peer-rx      186
resp               2,4,6,8    2,4,6,8        5           mdp-recv,mdp-send,mdp_peer,peer-evt,peer-rx      187
PASS: mdp_peer (library threads): the observer found both processes
PASS: mdp_peer (library threads): every process is allowed exactly the budget 2,4,6,8 and was only ever seen on its CPUs; the budget has 4 CPUs, no two of them siblings; the runner is outside it
PASS: mdp_peer (library threads): the runner's own reading of /proc (bench.placement) agrees
PASS: mdp_peer (library threads): no placement flag

Runs that cannot be placed:
$ tools/bench/run.py tools/bench/validate/sweeps/validate_known_cost.toml --runs-dir runs/validate/placement/refused-2_4 --cpus 2,4 --only variant=tcp_framed --only value=8 --only repeat=1    # exit 3, 0 s
  a CPU list shorter than the budget (2 CPUs for 4): state refused, exit 3: --cpus lists 2 CPUs, the CPU budget of this run is 4
PASS: a CPU list shorter than the budget (2 CPUs for 4) is refused with its reason, and no process was started
$ tools/bench/run.py tools/bench/validate/sweeps/validate_known_cost.toml --runs-dir runs/validate/placement/refused-2_4_6_999 --cpus 2,4,6,999 --only variant=tcp_framed --only value=8 --only repeat=1    # exit 3, 0 s
  a CPU that is not on this host (999): state refused, exit 3: environment check failed: tools/env/cpu.sh --governor any --profile any --no-ac --app-cpu 2,4,6,999 check differs (exit 1): FAIL: cpu999 is not online
PASS: a CPU that is not on this host (999) is refused with its reason, and no process was started
```

## 4. Warm-up removal

A responder with a ramp (`--work-initial-ns`, `--work-initial-for`): the first 3 s after its first request cost 400 us, then 100 us. A
steady stub is the control. The sweeps differ in the warm-up only: 4 s of an 8 s generation, or none. The known answer for the ramp
without warm-up is made of two other measurements of the same sweep: 3 s at the rate of a stub that is slow all the time and 5 s at the
rate of the steady stub, over 8 s. Bound (O-088): two rates agree within 10 %.

```
$ tools/bench/validate/validate.py warmup
ORIENTATION ONLY, profile=balanced, ac=on: numbers are not results

The responder's request costs W = 100000 ns; in the ramp stub the first 3 s after its first request cost 400000 ns. The requester's
window starts after the warm-up: 4 s of an 8 s generation (long), or at its start (none). 64 requests open, 3 repeats.
Stated bound: two rates agree when within 10 % (the sweep's spread limit).

$ tools/bench/run.py tools/bench/validate/sweeps/validate_warmup_long.toml --runs-dir runs/validate/warmup/steady-long --only value=64 --bench-dir runs/validate/warmup/stub-steady    # exit 0, 26 s
$ tools/bench/run.py tools/bench/validate/sweeps/validate_warmup_none.toml --runs-dir runs/validate/warmup/steady-none --only value=64 --bench-dir runs/validate/warmup/stub-steady    # exit 0, 27 s
$ tools/bench/run.py tools/bench/validate/sweeps/validate_warmup_long.toml --runs-dir runs/validate/warmup/ramp-long --only value=64 --bench-dir runs/validate/warmup/stub-ramp    # exit 0, 27 s
$ tools/bench/run.py tools/bench/validate/sweeps/validate_warmup_none.toml --runs-dir runs/validate/warmup/ramp-none --only value=64 --bench-dir runs/validate/warmup/stub-ramp    # exit 0, 26 s
$ tools/bench/run.py tools/bench/validate/sweeps/validate_warmup_long.toml --runs-dir runs/validate/warmup/slow-long --only value=64 --bench-dir runs/validate/warmup/stub-slow    # exit 0, 27 s

stub    warm-up  req/s (median)  spread  n
ramp       long            8808    0.1%  2
ramp       none            6406    0.9%  3
slow       long            2414    0.9%  3
steady     long            8827    0.1%  3
steady     none            8832    0.1%  2

Known answer for the ramp without warm-up: 3 s at the slow cost (2414 req/s) and 5 s at the steady cost (8827 req/s) over 8 s = 6422 req/s.
PASS: steady stub: with and without warm-up agree within 10 % (8832 vs 8827)
PASS: ramp stub, warm-up longer than the ramp: the rate is the steady one within 10 % (8808 vs 8827)
PASS: ramp stub, no warm-up: the rate differs from the steady one by more than 10 % (6406 vs 8827, -27 %)
PASS: ramp stub, no warm-up: the rate is the known one within 10 % (6406 vs predicted 6422)
```

Read: with a steady source the number does not depend on the warm-up (8832 against 8827); with the ramp it does, by the amount the ramp
makes it (-27 %, 6406 against a predicted 6422), and a warm-up longer than the ramp removes it (8808 against 8827). The `n` of 2 in two rows
is a run left out by the report's rules (a neighbour on the CPUs); the medians are of the runs that count.

## 5. Reproducibility and the noise floor

Two full invocations (tags A and B) of committed sweep files with `--quick` (3 s, 3 repeats, so every run is flagged `quick_override`
and `power_state`: orientation only): an iops sweep with the baselines (`msgsize_iops`: `tcp_framed`, `udp_mmsg`, the library at 64 B and
1 KiB) and a loss row (`reqresp_loss` at 1 and 5 %). The statistics are the report's (`tools/bench/lib/aggregate.py`); `run.py --compare`
is the runner's own, from the raw records. The library's rows of `msgsize_iops` are complete but left out of the report's numbers by the
failed `bounded_memory` verdict (F-021, fixed after this take), so the table of the report has four of the six points; `run.py --compare`, which reads every
complete run, judges all six and they agree. The `noise` check takes the library's 1 KiB point nine times (three invocations) with the CPUs'
frequency read from sysfs.

```
$ tools/bench/validate/validate.py repro
ORIENTATION ONLY, profile=balanced, ac=on: numbers are not results

Two full invocations (tags A and B, the same tree) of a committed sweep file, --quick (3 s, 3 repeats), a part of its points.
Statistics are the report's own (tools/bench/lib/aggregate.py): the median and spread of each point's repeats; the two
invocations agree at a point when the statistic of their two medians is within the sweep's limit.

$ tools/bench/run.py msgsize_iops --runs-dir runs/validate/repro/A --quick --only variant=tcp_framed,udp_mmsg,unoptimized --only value=64B,1KiB --tag A    # exit 0, 88 s
$ tools/bench/run.py msgsize_iops --runs-dir runs/validate/repro/B --quick --only variant=tcp_framed,udp_mmsg,unoptimized --only value=64B,1KiB --tag B    # exit 0, 88 s
$ run.py msgsize_iops --compare A/msgsize_iops B/msgsize_iops    # exit 0
variant      value    invocation A: median (n, spread) invocation B: median (n, spread)      A vs B   limit
tcp_framed   64             440922.3 (3,   0.4%)       438743.7 (3,   0.6%)       0.50%     10%  within
tcp_framed   1024           331353.5 (3,   0.2%)       333416.6 (3,   2.3%)       0.62%     10%  within
udp_mmsg     64             697549.1 (3,   1.9%)       694996.3 (3,   0.6%)       0.37%     10%  within
udp_mmsg     1024           488612.7 (3,   2.1%)       479200.9 (3,   2.9%)       1.94%     10%  within
unoptimized  64             367418.9 (3,   0.9%)       365494.6 (3,   1.7%)       0.53%     10%  within
unoptimized  1024           292433.5 (3,  15.7%)       301322.3 (3,   4.9%)       2.99%     10%  within
two invocations of msgsize_iops: agree within range_over_median 10%
variant     value  A: median (n, spread)  B: median (n, spread)  A vs B  CV of repeats (worst)  limit 10%
tcp_framed   1KiB     331354 (n 3, 0.2%)     333417 (n 3, 2.3%)    0.6%                   1.3%     within
tcp_framed    64B     440922 (n 3, 0.4%)     438744 (n 3, 0.6%)    0.5%                   0.3%     within
udp_mmsg     1KiB     488613 (n 3, 2.1%)     479201 (n 3, 2.9%)    1.9%                   1.6%     within
udp_mmsg      64B     697549 (n 3, 1.9%)     694996 (n 3, 0.6%)    0.4%                   1.0%     within
not in the report's numbers (both invocations): unoptimized at 1KiB: verdict_failed: bounded_memory
not in the report's numbers (both invocations): unoptimized at 64B: verdict_failed: bounded_memory
PASS: msgsize_iops: the two invocations agree at every point that has numbers (4 of 6) within the sweep's range_over_median 10 %
PASS: msgsize_iops: run.py --compare exits 0

$ tools/bench/run.py reqresp_loss --runs-dir runs/validate/repro/A --quick --only variant=unoptimized --only value=1,5 --tag A    # exit 0, 33 s
$ tools/bench/run.py reqresp_loss --runs-dir runs/validate/repro/B --quick --only variant=unoptimized --only value=1,5 --tag B    # exit 0, 33 s
$ run.py reqresp_loss --compare A/reqresp_loss B/reqresp_loss    # exit 0
variant      value    invocation A: median (n, spread) invocation B: median (n, spread)      A vs B   limit
unoptimized  1.0             11285.3 (3,   4.0%)        11145.0 (3,   6.5%)       1.25%     20%  within
unoptimized  5.0              2714.4 (3,   2.7%)         2755.0 (3,   4.0%)       1.49%     20%  within
two invocations of reqresp_loss: agree within range_over_median 20%
variant      value  A: median (n, spread)  B: median (n, spread)  A vs B  CV of repeats (worst)  limit 20%
unoptimized      1      11285 (n 3, 4.0%)      11145 (n 3, 6.5%)    1.3%                   3.4%     within
unoptimized      5       2714 (n 3, 2.7%)       2755 (n 3, 4.0%)    1.5%                   2.0%     within
PASS: reqresp_loss: the two invocations agree at every point that has numbers (2 of 2) within the sweep's range_over_median 20 %
PASS: reqresp_loss: run.py --compare exits 0

Noise floor of these repeats (the report's spread statistic, 3 repeats, per point and invocation): median 2.2 %, largest 6.5 %
```

```
$ tools/bench/validate/validate.py noise
ORIENTATION ONLY, profile=balanced, ac=on: numbers are not results

Three invocations of the library's one-way 1 KiB point of msgsize_iops (--quick, 3 repeats each), the CPUs' frequency read from
sysfs (scaling_cur_freq of the CPU each thread was on, every 20 ms) by the observer: does the rate follow the frequency?

$ tools/bench/run.py msgsize_iops --runs-dir runs/validate/noise/N1 --quick --only variant=unoptimized --only value=1KiB --tag N1    # exit 0, 15 s
$ tools/bench/run.py msgsize_iops --runs-dir runs/validate/noise/N2 --quick --only variant=unoptimized --only value=1KiB --tag N2    # exit 0, 15 s
$ tools/bench/run.py msgsize_iops --runs-dir runs/validate/noise/N3 --quick --only variant=unoptimized --only value=1KiB --tag N3    # exit 0, 15 s
invocation  repeat   msg/s  mean MHz of the CPUs  msg/s per MHz  cpu ns/msg
N1               1  261426                  3238           80.7        8572
N1               2  306031                  3344           91.5        8507
N1               3  259797                  3214           80.8        8584
N2               1  259093                  3245           79.9        8587
N2               2  312351                  3334           93.7        8537
N2               3  310551                  3364           92.3        8518
N3               1  261910                  3167           82.7        8498
N3               2  256709                  3134           81.9        8518
N3               3  309227                  3368           91.8        8452

range / median over the 9 repeats: rate 21.2 %; rate per MHz 16.7 %
PASS: nine repeats were taken
FAIL: the repeats of this point agree within the sweep's 10 % range / median (21.2 %)
the frequency does not explain the spread of the rate (21.2 % -> 16.7 % when divided by it)
```

Read: in this take two invocations agree within the sweep's limit at every point (the six of `msgsize_iops` by `--compare`, the two of
`reqresp_loss`), the largest difference 3.0 % (the library at 1 KiB, whose own repeats spread 15.7 % in A); the spread of three repeats
of a point is 0.2 to 6.5 % (median 2.2 %) except at that point. That point is the unstable one: in three takes of the check the two
invocations' medians differed by 1.8 %, 16.9 % (outside the sweep's 10 %) and 3.0 %, and the nine repeats of the `noise` check range
21 % (bimodal in the rate, about 260 and 310 thousand msg/s; the frequency of the CPUs explains a third; the CPU time per message is
steady to 1.8 %; F-022). The harness reproduces the noise of what it measures; the point does not reproduce within 10 % on this host.
Disposition (O-093): not a defect of the harness, P4 is not blocked, its noise floor (P4-S1) is taken per point from more than three
repeats, and from the CPU time per message where the rate is the noisy figure; the owner may read it as blocking.

## Hazards: CPU time and wall-clock

* **CPU time is not wall-clock.** A cost configured in CPU time (the stub) is recovered whatever the host does to the clock speed or to the
  scheduling; a rate is wall-clock and moves with the frequency, with a neighbour on a CPU of the budget, and with where the threads were
  put (F-022). The two figures of a point should be read together; the CPU per request was steadier than the rate at every point of this
  report.
* **Ticks.** `utime` and `stime` of `/proc` are whole ticks (10 ms) and each is cut: a process of 3.7 s of CPU is read to 0.3 %; the
  collectors' sample and a second reader of `/proc` agree to the tick, but both can be 20 ms below the scheduler's run time. A short run
  (`--quick`, 3 s) reads its CPU with up to 1 % of truncation. The peer's `getrusage` is finer and is taken before its outputs are written.
* **What a "message" costs depends on what else the process does.** CPU per request includes the polling and the wake-ups of both
  processes: at 8 requests open it was 16.8 us with a free responder and 15.8 us at 64: the cost per request is not a constant of a
  program, and the stub's addition is recovered as a difference, not as a total.
* **A neighbour.** The runner measures the other work on the budget's CPUs before each run and flags `noisy_neighbour` above 20 %; in
  this report a few runs were left out so (`n` of 2) and one placement take had both runs excluded: the checks that judge structure read
  every complete run, those that judge numbers read the runs that count.
* **Not validated here:** netem (root, owner), the `performance` profile (every number is orientation only), the physical and namespace
  environments, SMT-sibling sharing where a sweep asks for it (this host's budget picks one thread per core and the check holds that), and
  the raw UDP rows of the shim sweep (F-020).

## Gate

The deterministic part is the gate step "harness validation" of `run_tests.sh`; with it the gate runs `tests/bench/test_sweep.py` (the
shim's command lines read by its parser, F-019), `tests/bench/run_bench_tests.py` (the stub's lower bounds, by `meson test -C build
bench`) and the generators. Ledger: O-087 to O-093.
