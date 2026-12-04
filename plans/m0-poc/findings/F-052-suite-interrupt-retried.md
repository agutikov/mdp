# F-052 — a Ctrl-C that ends the command of an item is taken by the suite for a failure and the item is run again

**Kind:** bug (benchmark process). **Status:** found by the owner (Ctrl-C during `validate-loss` of `runs/suite-unoptimized-cea1fbaf65da-quick-par11-1`), fixed, regression ([regressions.md](regressions.md)).

The suite stops on an interrupt (SIGINT, SIGTERM): exit 130, the state saved, the item that was running taken again by `run --resume` (design page, section 11). That holds only when the
suite's own main thread is the one that sees the signal while it waits for the item's command. Ctrl-C sends SIGINT to the whole foreground process group, so the command (a Python tool
such as `validate.py`, the runner) gets it too and ends by it: `subprocess` reports the exit status as `-2`. `Collection.run_command` returns that to its callers, which treat only
the status `130` as an interrupt (`invoke_all`, `take_command_item`); `-2` is a failure: the item is run **once more** (`retries`), a second `-2` ends it `failed`, and `suite.json`
records `failed` with `exit -2 after 2 attempts`. With `--jobs N` the item is waited for by a thread of its own, never the main thread, so the command's end is the only thing the
thread sees before the main thread has set the suite's stop flag: this is the owner's case (`attempts.json`: `"attempts": 2, "exit": -2`; the log of the item ends with the
`KeyboardInterrupt` traceback of `validate.py`, then `exit -2`, `attempt 2: exit -2`; the first attempt was a real failure of the check, `exit 1`). In a sequential run the main thread
mostly wins the race and raises first; a SIGINT sent to the command alone (`kill -INT PID`) shows the same.

```
$ tools/witnesses/F-052/run.sh
suite exit status after the command was interrupted: 130
validate-placement: interrupted, attempts recorded none
validate-netem taken afterwards: False
```

(the output above is the fixed behaviour; against the tree before the fix the witness printed `exit status 0`, `validate-placement: ran, attempts recorded 2` and `validate-netem taken afterwards: True`: the interrupted command was started again, passed, and the
suite went on as if nothing had been pressed.)

Fixed: a command that ends by SIGINT or SIGTERM (`-2`, `-15`, or the runner's `130`) is an interrupt wherever it is seen (`Collection.run_command` raises `KeyboardInterrupt`; the checks of `130` in `invoke_all` and `take_command_item` are gone), no command is started once the stop flag is set, and every item that was running when the suite stops on an interrupt is recorded `interrupted` (never `failed`, never run again in the same run); `check` names it (`GAP`) and `run --resume` takes it again. The witness's expected output records the fixed behaviour.
