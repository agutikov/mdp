"""Shared pieces of the collectors.

Every collector returns a dict. A figure that was collected is `{"available": True, ...}`; one that could not be
collected is `{"available": False, "reason": "..."}` and carries no value: an unavailable figure is never a zero.
"""
import os
import shutil

VERSION = 1


def ok(**fields):
    out = {"available": True}
    out.update(fields)
    return out


def unavailable(reason, **extra):
    out = {"available": False, "reason": reason}
    out.update(extra)
    return out


def read_text(path):
    """The text of a file, or None with the reason (the OS error) as the second result. Read-only."""
    try:
        with open(path, "r") as f:
            return f.read(), None
    except OSError as e:
        return None, "%s: %s" % (path, e.strerror or e)


def read_int(path):
    text, why = read_text(path)
    if text is None:
        return None, why
    try:
        return int(text.strip()), None
    except ValueError:
        return None, "%s: not a number: %r" % (path, text.strip()[:40])


def which(tool):
    """The path of a tool on PATH, or None. Reads the PATH of the environment at the call."""
    return shutil.which(tool)


def proc_root(pid):
    """The /proc directory of a process (its own network namespace is read through it)."""
    return "/proc/%d" % pid if pid else "/proc/self"


def walk(doc, path=""):
    """Every dict of a collected document with its path: used by the checks and the field registry."""
    if isinstance(doc, dict):
        yield path, doc
        for k, v in doc.items():
            yield from walk(v, path + "/" + str(k))
    elif isinstance(doc, list):
        for i, v in enumerate(doc):
            yield from walk(v, path + "/" + str(i))


def hz():
    return os.sysconf("SC_CLK_TCK")
