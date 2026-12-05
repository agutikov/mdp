# F-068 — `mdp_peer` cannot write `--json`, `--verdicts` or `--summary-csv`, says nothing and exits 0

**Kind:** bug (test peer: the run's results are lost and the run reports success). **Status:** confirmed (`tools/witnesses/F-068`),
open: filed by P4a-S3 (the review), not fixed there.

**Reproduction** (after `ninja -C build`):

```
$ tools/witnesses/F-068/run.sh
--json into a directory that does not exist: exit status 0, file written: no, output: none
--verdicts into a directory that does not exist: exit status 0, file written: no, output: none
--summary-csv into a directory that does not exist: exit status 0, file written: no, output: none
--csv into a directory that does not exist: exit status 2, file written: no, output: mdp_peer: cannot write TMP/no-such-directory/out
```

**Cause.** The runner opens the three files after the run and writes into the streams without looking at them
(`src/peer/runner.cc:1283` to `1294`); `--csv` is opened before the run and refused (`runner.cc:1185`). A write that fails later
(a full disk) is not seen either. `docs/peer.md` gives exit status 2 for a setup error. The tools that read the documents notice a
missing file; a person or a script that trusts the status does not.

**What a fix has to keep.** The status of a run whose files are written; a file that cannot be written is named on standard error
and the status is not 0. Whether the paths are also opened before the run (as `--csv`) decides when the error is seen.
