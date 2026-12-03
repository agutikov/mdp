"""Plots of a sweep: a source file and a rendered picture stamped with the hash of the source.

The source of a plot is `plots/<sweep>.<kind>.plot.json`: everything the picture draws (title, axes, series with their points
and error bars, the orientation label), written canonically. The picture `plots/<sweep>.<kind>.svg` is rendered from it by
matplotlib (pinned in tools/requirements.txt) and carries, right after the XML declaration, the comment

    <!-- source: <sweep>.<kind>.plot.json sha256 <hex of the source file> ; renderer matplotlib <version> -->

so a picture that does not match its source is found without rendering. The rendering is deterministic: no date, fixed hash
salt for the element ids, text kept as text (no font outlines), no backend choice by the host.

A class has its own axes: a plot is made of one sweep, a sweep has one class, so the classes never share an axis.
"""
import hashlib
import io
import json
import re

from . import aggregate as ag

# One colour per variant (fixed: the colour follows the entity, never its rank), light surface palette of the data-viz skill.
COLORS = {"unoptimized": "#257de0", "optimized": "#f47230", "original": "#6a4ce2", "tcp_framed": "#008a17", "udp_mmsg": "#f2a600",
          "udp_raw": "#ee7fac", "iperf_tcp": "#00b894", "iperf_udp": "#666666"}
MARKERS = {"unoptimized": "o", "optimized": "s", "original": "D", "tcp_framed": "^", "udp_mmsg": "v", "udp_raw": "P", "iperf_tcp": "X",
           "iperf_udp": "*"}
INK, INK2, GRID = "#191919", "#666666", "#dddddd"
UNITS = {"reqresp": "requests per second", "iops": "messages per second", "bulk": "payload GB/s"}
AXIS_LABELS = {
    "size": "message size", "outstanding": "outstanding requests", "loss": "packet loss (%)", "rtt": "round trip set by netem (s)",
    "offered_load": "offered load (% of the closed-loop maximum)", "peers": "peers", "cores": "CPUs", "sockbuf": "socket buffer",
    "transfer": "background transfer", "mtu": "MTU (bytes)", "duplication": "duplication (%)", "reorder": "reordering (%)",
    "tcp_buffer": "TCP read buffer", "block_size": "block size", "burst_drop": "burst length (datagrams)", "outage": "outage (s)",
}
LOSS_PARAMS = ("loss",)
KINDS = ("throughput", "latency", "cpu", "loss", "rtt")


def canonical(spec):
    return (json.dumps(spec, indent=1, sort_keys=True) + "\n").encode()


def source_hash(spec_bytes):
    return hashlib.sha256(spec_bytes).hexdigest()


# ------------------------------------------------------------------------------------------------------------------- specs
def axis_of(param, values):
    """(scale, [[position, label]]) for the values of the varied parameter: numbers on a number axis (log when they span two
    decades, symlog with zero), anything else one position per value in the order of ag.value_key."""
    vals = sorted({json.dumps(v): v for v in values}.values(), key=ag.value_key)
    if vals and all(ag.number(v) for v in vals):
        pos = [float(v) for v in vals]
        positive = [x for x in pos if x > 0]
        scale = "linear"
        if positive and len(positive) == len(pos) and max(positive) / min(positive) >= 100:
            scale = "log"
        elif positive and len(positive) < len(pos) and max(positive) / min(positive) >= 10:
            scale = "symlog"  # a zero among values that span a decade: the small ones would sit on it
        return scale, [[x, ag.value_text(param, v)] for x, v in zip(pos, vals)], {json.dumps(v): x for v, x in zip(vals, pos)}
    return "linear", [[float(i), ag.value_text(param, v)] for i, v in enumerate(vals)], {json.dumps(v): float(i) for i, v in enumerate(vals)}


def series_for(points, param, metric, positions, lo="min", hi="max"):
    out = []
    for variant in sorted({p["variant"] for p in points}):
        pts = []
        for p in sorted((q for q in points if q["variant"] == variant), key=lambda q: ag.value_key(q["value"])):
            st = p["stats"].get(metric)
            if st is None:
                continue
            pts.append([positions[json.dumps(p["value"])], st["median"], st[lo], st[hi], ag.value_text(param, p["value"])])
        if pts:
            out.append({"label": variant, "color": COLORS.get(variant, INK2), "marker": MARKERS.get(variant, "o"), "dash": "solid", "points": pts})
    return out


def banner(points):
    if any(p["orientation"] for p in points):
        return "ORIENTATION ONLY"
    return ""


def base_spec(sweep, klass, kind, title, param, points, xscale, xticks):
    return {"sweep": sweep, "class": klass, "kind": kind, "title": title, "xlabel": AXIS_LABELS.get(param, param), "xscale": xscale,
            "xticks": xticks, "orientation_only": any(p["orientation"] for p in points), "yscale": "linear", "ylabel": "", "series": []}


def specs_of(sweep, klass, param, points):
    """{kind: spec} of the plots a sweep has: throughput, latency (when round trips were measured), cpu, and loss / rtt where
    the parameter is one."""
    points = [p for p in points if p["stats"]]
    if not points:
        return {}
    primary = ag.PRIMARY[klass]
    xscale, xticks, positions = axis_of(param, [p["value"] for p in points])
    note = "median of the repeats, bars from the smallest to the largest"
    out = {}

    s = base_spec(sweep, klass, "throughput", "throughput vs %s" % param, param, points, xscale, xticks)
    s["ylabel"] = UNITS[klass]
    s["note"] = note
    s["series"] = series_for(points, param, primary, positions)
    s["ymin_zero"] = True
    out["throughput"] = s

    # latency against throughput: one curve per variant and percentile, labelled with the parameter value at each point
    lat = []
    for variant in sorted({p["variant"] for p in points}):
        for metric, dash, label in (("rtt_p50_us", "solid", "p50"), ("rtt_p99_us", "dash", "p99"), ("rtt_p999_us", "dot", "p99.9")):
            pts = []
            for p in sorted((q for q in points if q["variant"] == variant), key=lambda q: ag.value_key(q["value"])):
                if metric in p["stats"] and primary in p["stats"]:
                    pts.append([p["stats"][primary]["median"], p["stats"][metric]["median"], p["stats"][metric]["min"],
                                p["stats"][metric]["max"], ag.value_text(param, p["value"])])
            if pts:
                lat.append({"label": "%s %s" % (variant, label), "color": COLORS.get(variant, INK2), "marker": MARKERS.get(variant, "o"),
                            "dash": dash, "points": pts, "annotate": label == "p50"})
    if lat:
        s = base_spec(sweep, klass, "latency", "round-trip latency vs throughput (points labelled by %s)" % param, param, points,
                      "linear", [])
        s["xlabel"] = UNITS[klass]
        s["ylabel"] = "round trip (us)"
        s["yscale"] = "log"
        s["note"] = "median of the repeats, bars from the smallest to the largest; percentiles of the worst load source"
        s["series"] = lat
        out["latency"] = s

    cpu_metric = "cpu_ns_per_byte" if klass == "bulk" else "cpu_ns_per_unit"
    cpu = series_for(points, param, cpu_metric, positions)
    if cpu:
        s = base_spec(sweep, klass, "cpu", "CPU per %s vs %s" % ("byte" if klass == "bulk" else ag.UNIT_WORD[klass], param),
                      param, points, xscale, xticks)
        s["ylabel"] = "CPU of every process, ns per %s" % ("payload byte" if klass == "bulk" else ag.UNIT_WORD[klass])
        s["note"] = note
        s["series"] = cpu
        s["ymin_zero"] = True
        out["cpu"] = s

    if param in LOSS_PARAMS:
        series = []
        for variant in sorted({p["variant"] for p in points}):
            mine = sorted((q for q in points if q["variant"] == variant and primary in q["stats"]), key=lambda q: ag.value_key(q["value"]))
            if len(mine) < 2 or mine[0]["stats"][primary]["median"] == 0:
                continue
            base = mine[0]["stats"][primary]["median"]
            series.append({"label": variant, "color": COLORS.get(variant, INK2), "marker": MARKERS.get(variant, "o"), "dash": "solid",
                           "points": [[positions[json.dumps(q["value"])], 100 * q["stats"][primary]["median"] / base,
                                       100 * q["stats"][primary]["min"] / base, 100 * q["stats"][primary]["max"] / base,
                                       ag.value_text(param, q["value"])] for q in mine]})
        if series:
            s = base_spec(sweep, klass, "loss", "throughput kept under loss", param, points, xscale, xticks)
            s["ylabel"] = "% of the lowest-loss point's median"
            s["note"] = "each variant against its own lowest-%s point; " % param + note
            s["series"] = series
            s["ymin_zero"] = True
            out["loss"] = s
    if param == "rtt":
        series = []
        for metric, dash, label in (("rtt_p50_us", "solid", "p50"), ("rtt_p99_us", "dash", "p99")):
            for sr in series_for(points, param, metric, positions):
                series.append(dict(sr, label="%s %s" % (sr["label"], label), dash=dash))
        if series:
            s = base_spec(sweep, klass, "rtt", "measured round trip vs the round trip set", param, points, xscale, xticks)
            s["ylabel"] = "measured round trip (us)"
            s["yscale"] = "log"
            s["note"] = note
            s["series"] = series
            out["rtt"] = s
    return out


# ----------------------------------------------------------------------------------------------------------------- render
def renderer_version():
    try:
        import matplotlib
    except ImportError:
        return None
    return matplotlib.__version__


def render(spec, spec_name, spec_bytes):
    """The SVG (bytes) of a spec. Needs matplotlib."""
    import matplotlib
    matplotlib.use("svg")
    import matplotlib.pyplot as plt
    from matplotlib.ticker import FixedLocator, FuncFormatter, NullLocator

    rc = {"svg.hashsalt": "mdp-bench-report", "svg.fonttype": "none", "font.family": "sans-serif", "font.sans-serif": ["DejaVu Sans"],
          "axes.edgecolor": GRID, "axes.labelcolor": INK, "xtick.color": INK2, "ytick.color": INK2, "text.color": INK,
          "axes.spines.top": False, "axes.spines.right": False, "axes.grid": True, "grid.color": GRID, "grid.linewidth": 0.6,
          "figure.facecolor": "white", "axes.facecolor": "white", "savefig.facecolor": "white"}
    with plt.rc_context(rc):
        fig, ax = plt.subplots(figsize=(8.0, 4.8), dpi=100)
        multi = len(spec["series"]) > 1
        for sr in spec["series"]:
            xs = [p[0] for p in sr["points"]]
            ys = [p[1] for p in sr["points"]]
            lo = [max(p[1] - p[2], 0) for p in sr["points"]]
            hi = [max(p[3] - p[1], 0) for p in sr["points"]]
            style = {"solid": "-", "dash": "--", "dot": ":"}[sr["dash"]]
            ax.errorbar(xs, ys, yerr=[lo, hi], color=sr["color"], linestyle=style, linewidth=1.6, marker=sr["marker"], markersize=5,
                        markeredgecolor="white", markeredgewidth=0.8, elinewidth=0.9, capsize=2.5, label=sr["label"])
            if sr.get("annotate"):
                for p in sr["points"]:
                    ax.annotate(p[4], (p[0], p[1]), textcoords="offset points", xytext=(4, 4), fontsize=7, color=INK2)
        ax.set_xscale("symlog" if spec["xscale"] == "symlog" else spec["xscale"])
        if spec["xscale"] == "symlog":
            pos = [t[0] for t in spec["xticks"] if t[0] > 0]
            ax.set_xscale("symlog", linthresh=min(pos) if pos else 1.0)
        ax.set_yscale(spec["yscale"])
        if spec["xticks"]:
            ax.xaxis.set_major_locator(FixedLocator([t[0] for t in spec["xticks"]]))
            labels = {t[0]: t[1] for t in spec["xticks"]}
            ax.xaxis.set_major_formatter(FuncFormatter(lambda x, _p: labels.get(x, "")))
            ax.xaxis.set_minor_locator(NullLocator())
            if len(spec["xticks"]) > 8:
                for lab in ax.get_xticklabels():
                    lab.set_rotation(45)
                    lab.set_ha("right")
        if spec.get("ymin_zero") and spec["yscale"] == "linear":
            ax.set_ylim(bottom=0)
        ax.set_xlabel(spec["xlabel"])
        ax.set_ylabel(spec["ylabel"])
        head = "%s (class %s)" % (spec["sweep"], spec["class"]) + ("   ORIENTATION ONLY" if spec["orientation_only"] else "")
        ax.set_title(head + "\n" + spec["title"], fontsize=9, loc="left", color=INK)
        if multi:
            ax.legend(frameon=False, fontsize=8, loc="best")
        fig.text(0.01, 0.01, spec.get("note", ""), fontsize=7, color=INK2, ha="left", va="bottom")
        if spec["orientation_only"]:
            fig.text(0.5, 0.5, "ORIENTATION ONLY", fontsize=40, color=INK, alpha=0.10, rotation=25, ha="center", va="center")
        fig.tight_layout(rect=(0, 0.03, 1, 1))
        buf = io.BytesIO()
        fig.savefig(buf, format="svg", metadata={"Date": None, "Title": spec_name})
        plt.close(fig)
    text = buf.getvalue().decode()
    stamp = "<!-- source: %s sha256 %s ; renderer matplotlib %s -->" % (spec_name, source_hash(spec_bytes), renderer_version())
    head, sep, rest = text.partition("?>")
    return (head + sep + "\n" + stamp + rest).encode()


STAMP = re.compile(rb"<!-- source: (\S+) sha256 ([0-9a-f]{64}) ; renderer matplotlib (\S+) -->")


def stamp_of(svg_bytes):
    m = STAMP.search(svg_bytes)
    return (m.group(1).decode(), m.group(2).decode(), m.group(3).decode()) if m else None
