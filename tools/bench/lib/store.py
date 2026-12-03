"""runs/<sweep>/<run-id>/: the folder of a run, its identity and its state.

The run id is content-addressed: a readable prefix (variant, varied value, repeat) and a hash of what the run is (sweep,
variant, value, repeat, the commit, with a hash of the uncommitted changes when the tree is dirty, the quick override and
the tag). The same run of the same tree has the same folder, so a second invocation finds what the first finished; a
changed tree, a quick run and a tagged repeat have another one.

status.json: state running | complete | incomplete | failed | refused, the reason, the runner's pid. A folder left in state
`running` by a runner that is gone (killed) is incomplete. Only `complete` is skipped when a sweep is run again.
"""
import hashlib
import json
import os
import re
import shutil
import time

STATES = ("running", "complete", "incomplete", "failed", "refused")
STATUS = "status.json"


def slug(text):
    return re.sub(r"[^A-Za-z0-9_.=+-]+", "_", str(text))


def run_id(run, commit, quick, tag):
    value = list(run["vary"].values())[0]
    param = list(run["vary"])[0]
    key = json.dumps([run["sweep"], run["variant"], param, value, run["repeat"], commit, quick, tag], sort_keys=True)
    return "%s.%s=%s.r%d.%s" % (run["variant"], slug(param), slug(value), run["repeat"], hashlib.sha256(key.encode()).hexdigest()[:10])


def sweep_dir(runs_dir, sweep):
    return os.path.join(runs_dir, sweep)


def run_dir(runs_dir, sweep, rid):
    return os.path.join(runs_dir, sweep, rid)


def pid_alive(pid):
    try:
        os.kill(pid, 0)
    except ProcessLookupError:
        return False
    except PermissionError:
        return True
    return True


def read_status(d):
    try:
        with open(os.path.join(d, STATUS)) as f:
            return json.load(f)
    except (OSError, ValueError):
        return None


def write_status(d, state, reason="", **extra):
    assert state in STATES
    os.makedirs(d, exist_ok=True)
    doc = {"state": state, "reason": reason, "runner_pid": os.getpid(), "time": time.strftime("%Y-%m-%dT%H:%M:%S")}
    doc.update(extra)
    tmp = os.path.join(d, STATUS + ".tmp")
    with open(tmp, "w") as f:
        json.dump(doc, f, indent=1)
        f.write("\n")
    os.replace(tmp, os.path.join(d, STATUS))


def state_of(d):
    """The state of a folder: its status, a `running` of a dead runner counted as incomplete; None when there is none."""
    st = read_status(d)
    if st is None:
        return None
    if st["state"] == "running" and not pid_alive(st.get("runner_pid", 0)):
        return "incomplete"
    return st["state"]


def mark_stale(d):
    """Writes down that an interrupted run is incomplete (the runner that was running it is gone)."""
    if state_of(d) == "incomplete" and read_status(d)["state"] == "running":
        write_status(d, "incomplete", "the runner (pid %d) was interrupted" % read_status(d).get("runner_pid", 0))


def clear(d):
    """Empties a folder that is to be run again (what an earlier attempt left is not a part of the new run)."""
    if os.path.isdir(d):
        shutil.rmtree(d)
    os.makedirs(d)
