"""noise.py: the measured noise bound that report.py reads from `noise.json` (committed beside the results).

The file is data, written by `tools/bench/noise.py derive` from repeated runs (the method is stated in the file and in
tools/bench/README.md). A comparison of two medians is "within noise" when their ratio is within the bound of 1:

    bound of a comparison = the largest of the class's bound and the bound of each of the two points, when the file lists the point

so a point the measurements showed to be noisier than its class (a bimodal one) is allowed what it measured and the others are not.

    {
      "schema": 1,
      "state": "the host state of the measurements: orientation only, profile=..., governor=...",
      "method": "text: what the bound is and how it was taken",
      "source": "the command that takes it again",
      "classes": {"reqresp": {"bound_percent": 9.5, "points": 40}, "iops": {...}, "bulk": {...}},
      "points": [{"sweep": "msgsize_iops", "variant": "unoptimized", "value": "1KiB", "bound_percent": 21.0, "note": "..."}]
    }

`classes` must hold every class a report meets (a class without a bound is an error, never a silent default); `points` may be empty.
"""
import json

SCHEMA = 1
CLASSES = ("reqresp", "iops", "bulk")


class NoiseError(ValueError):
    pass


def percent(v, where, problems):
    if isinstance(v, bool) or not isinstance(v, (int, float)) or not (v == v) or v <= 0 or v > 1000:
        problems.append("%s: bound_percent must be a number above 0 and at most 1000, not %r" % (where, v))
        return None
    return float(v)


class Noise:
    def __init__(self, doc, path=""):
        problems = []
        self.path = path
        if not isinstance(doc, dict):
            raise NoiseError("%s: not a JSON object" % path)
        if doc.get("schema") != SCHEMA:
            problems.append("schema must be %d" % SCHEMA)
        for k in ("state", "method", "source"):
            if not isinstance(doc.get(k), str) or not doc[k].strip():
                problems.append("%s: a non-empty text is required" % k)
        self.state = doc.get("state", "")
        self.classes = {}
        classes = doc.get("classes")
        if not isinstance(classes, dict):
            problems.append("classes: an object is required")
            classes = {}
        for k in classes:
            if k not in CLASSES:
                problems.append("classes: %r is not a class (%s)" % (k, ", ".join(CLASSES)))
        for k in CLASSES:
            if k not in classes:
                problems.append("classes: %s is missing" % k)
            elif not isinstance(classes[k], dict):
                problems.append("classes.%s: an object is required" % k)
            else:
                p = percent(classes[k].get("bound_percent"), "classes." + k, problems)
                if p is not None:
                    self.classes[k] = p
        self.points = {}
        points = doc.get("points", [])
        if not isinstance(points, list):
            problems.append("points: a list is required")
            points = []
        for i, pt in enumerate(points):
            where = "points[%d]" % i
            if not isinstance(pt, dict) or not all(isinstance(pt.get(k), str) and pt.get(k) for k in ("sweep", "variant", "value")):
                problems.append("%s: sweep, variant and value (text) are required" % where)
                continue
            key = (pt["sweep"], pt["variant"], pt["value"])
            if key in self.points:
                problems.append("%s: %s listed twice" % (where, "/".join(key)))
            p = percent(pt.get("bound_percent"), where, problems)
            if p is not None:
                self.points[key] = p
        if problems:
            raise NoiseError("%s: %s" % (path or "noise file", "; ".join(problems)))

    def bound(self, sweep, klass, variant, reference, value_text):
        """(percent, what it is): the class's bound, or the larger bound of a listed point of the comparison."""
        best, what = self.classes[klass], "class %s" % klass
        for v in (variant, reference):
            p = self.points.get((sweep, v, value_text))
            if p is not None and p > best:
                best, what = p, "point %s/%s" % (v, value_text)
        return best, what


def load(path):
    try:
        with open(path, "rb") as f:
            doc = json.load(f)
    except OSError as e:
        raise NoiseError("%s: %s" % (path, e.strerror))
    except ValueError as e:
        raise NoiseError("%s: not JSON (%s)" % (path, e))
    return Noise(doc, path)
