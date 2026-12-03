# Candidate brief (copy per candidate, one file under `candidates/`)

**Id and name.** `opt-<area>-<n>`: one line saying what changes.

**Evidence.** The P4-S8 bottleneck entry and the cost ids (S-, R-, P-, A-); the command that re-takes the profile.

**Hypothesis and arithmetic.** "Removing X lowers cost per message from a to b because ...; the share of the
target metric recoverable is s, so the sweep `<name>` moves by about s." The arithmetic is checked against the
profile before any code.

**Alternatives.** The variants compared in the microbenchmark (same interface), with the realistic input taken
from which P4 run.

**Files in scope.** Only these change. Public headers change only if the stage says so (an API change waits for a ruling).

**Must move.** Sweep files and the metric; the expected direction and size.

**Must not move.** Sweep files and metrics that stay inside the noise bound (always: delivered set and bytes,
verdicts, `bounded_memory`, latency tail of the primary workload).

**Invariance.** Scenarios of the invariance command that exercise the change (loss, reordering, restart, stop, large
messages where the area is touched).

**Revert condition.** The numeric condition that makes it a negative result.

**Outcome** (filled after the run). Kept or rejected; alone and cumulative numbers with spread and the build
ids; the complexity note; for a rejection the file under `evaluation/`.
