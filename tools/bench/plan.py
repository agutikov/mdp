#!/usr/bin/env python3
"""plan.py: expands sweep files into concrete run plans, and prints them (--dry-run).

    plan.py FILE... --dry-run        every run of the sweeps, with the environment commands and the processes' command lines
    plan.py FILE... --json           the same as one JSON document (what the runner reads)
    plan.py --all --summary          one line per committed sweep: class, status, points, variants, runs
    plan.py --all --check            expand every committed sweep; fails when a file is invalid or does not expand

A plan is one run: (repeat, point of the varied parameter, variant). The order is repeat-major (every point of every variant
once, then the next repeat), so a drift of the host spreads over the points instead of lining up with one. The seed of a run
is its repeat number. Nothing here starts a process, builds anything or touches the host.

The command lines carry placeholders that the runner (tools/bench/run.py) fills in: {mdp_peer} {tcp_framed} {udp_mmsg}
{original_peer} (the built binaries), {listen:NAME} and {addr:NAME} (the address of a process, chosen when it starts),
{out}/FILE (the run's output folder), {reference_rate} and {rate_mps:PCT} (the closed-loop maximum of the same point, taken
by the calibration driver, and a percentage of it), {rate_bps:PCT} likewise in bits per second. A variant that takes other
arguments than mdp_peer gets its own mapping below; the original has positional arguments only (listen address and port, then
the peer's) and no other knob, and is killed when the duration is over.
"""
import json
import os
import shlex
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import sweep as sw  # noqa: E402

OVERLOAD_PERCENT = 150  # "overload" is this share of the calibrated maximum
BURST_AT = 100000  # burst_drop: the data datagram of a requester at which the burst starts (a few seconds in at 30 thousand requests/s: after the 2 s warm-up, inside the measured window)
SHIM_TAIL_S = 30  # the shim (tools/udp_shim.py) is told to run this many seconds beyond the duration and ends by itself: a run with a shim lasts duration + this
HOLD_AFTER_WARMUP = 1.0  # hold: the request is chosen this many seconds after the warm-up (the shim counts from its first datagram)
LOCALHOST = "127.0.0.1"


def fmt_bytes(n):
    for unit, size in (("GiB", 1 << 30), ("MiB", 1 << 20), ("KiB", 1 << 10)):
        if n >= size and n % size == 0:
            return "%d%s" % (n // size, unit)
    return str(n)


def fmt_s(x):
    return "%gs" % x


def fmt_ms(x):
    return "%gms" % (x * 1000)


def fmt_num(x):
    return "%g" % x


def topology_counts(p):
    n = p["peers"] if p["topology"] != "1:1" else 1
    return {"1:1": (1, 1), "N:1": (n, 1), "1:N": (1, n), "N:N": (n, n)}[p["topology"]]


def netem_args(p):
    args = []
    if p["loss"]:
        args += ["--loss", fmt_num(p["loss"])]
    if p["burst_loss"]:
        args += ["--burst-loss", "%s:%d" % (fmt_num(p["burst_loss"][0]), p["burst_loss"][1])]
    if p["rtt"] is not None:
        args += ["--rtt", fmt_ms(p["rtt"])]
    if p["duplication"]:
        args += ["--duplicate", fmt_num(p["duplication"])]
    if p["reorder"]:
        args += ["--reorder", fmt_num(p["reorder"])]
    return args


def environment(sweep, p):
    kind = sweep.env["kind"]
    env = {"kind": kind, "setup": [], "check": [], "teardown": [], "notes": []}
    env["check"].append(["tools/env/cpu.sh", "check"])
    if kind == "loopback":
        env["check"].insert(0, ["tools/env/loopback.sh", "check"])
        if p["sockbuf"] != "default":
            env["setup"].append(["tools/env/sysctl.sh", "--buffers", str(p["sockbuf"]), "up"])
            env["check"].append(["tools/env/sysctl.sh", "--buffers", str(p["sockbuf"]), "check"])
            env["teardown"].append(["tools/env/sysctl.sh", "down"])
        return env
    if kind == "physical":
        env["notes"].append("the owner provides the hosts and the link (%s); no script here changes them" % sweep.env["description"])
        return env
    setup = [["tools/env/netns.sh", "--mtu", str(p["mtu"]), "up"]]
    check = [["tools/env/netns.sh", "--mtu", str(p["mtu"]), "check"]]
    down = [["tools/env/netns.sh", "down"]]
    if p["offload"] == "off":
        setup.append(["tools/env/offload.sh", "--all", "off", "up"])
        check.append(["tools/env/offload.sh", "--all", "off", "check"])
        down.insert(0, ["tools/env/offload.sh", "down"])
    if p["sockbuf"] != "default":
        setup.append(["tools/env/sysctl.sh", "--buffers", str(p["sockbuf"]), "up"])
        check.append(["tools/env/sysctl.sh", "--buffers", str(p["sockbuf"]), "check"])
        down.insert(0, ["tools/env/sysctl.sh", "down"])
    args = netem_args(p)
    if args:
        setup.append(["tools/env/netem.sh"] + args + ["up"])
        down.insert(0, ["tools/env/netem.sh", "down"])
    check.append(["tools/env/netem.sh"] + args + ["check"])  # no parameter: demands the clean path
    env["setup"], env["teardown"] = setup, down
    env["check"] = check + env["check"]
    return env


def labels_of(sweep, variant):
    out = list(sweep.labels) + list(sweep.env_labels if hasattr(sweep, "env_labels") else [])
    out += list(sw.VARIANTS[variant].labels)
    if sweep.env["kind"] == "loopback":
        out.append("loopback")
    return list(dict.fromkeys(out))


def _out(name, ext):
    return "{out}/%s.%s" % (name, ext)


def _outputs(name):
    return ["--json", _out(name, "json"), "--csv", _out(name, "csv"), "--verdicts", _out(name, "verdicts.json")]


def _filter_args(sweep, p, role, variant):
    """The library's filter on what this peer sends (loopback, mdp_peer): loss both ways, the rest as asked."""
    if sweep.env["kind"] != "loopback" or variant.kind != "mdp":
        return []
    args = []
    if sweep.env["loss_via"] == "library":
        if p["loss"]:
            args += ["--drop-rate", fmt_num(p["loss"] / 100)]
        if p["duplication"]:
            args += ["--dup-rate", fmt_num(p["duplication"] / 100)]
        if p["reorder"]:
            args += ["--reorder-rate", fmt_num(p["reorder"] / 100)]
        if p["burst_loss"]:
            pct, length = p["burst_loss"]
            period = round(length * 100 / pct)
            args += ["--script", "drop@1x%d/%d" % (length, max(period, length + 1))]
        if role == "requester":
            if p["outage"]:
                args += ["--outage", fmt_s(p["outage"])]
            if p["burst_drop"]:
                args += ["--script", "drop@%dx%d" % (BURST_AT, p["burst_drop"])]
    return args


def processes(sweep, p, variant_name, repeat):
    """The processes of one run and their command lines (placeholders unfilled)."""
    v = sw.VARIANTS[variant_name]
    senders, receivers = topology_counts(p)
    D, W = fmt_s(sweep.duration_s), fmt_s(sweep.warmup_s)
    pat = p["pattern"]
    size = str(p["size"])
    open_loop = p["offered_load"] != "max"
    pct = OVERLOAD_PERCENT if p["offered_load"] == "overload" else p["offered_load"]
    netns = sweep.env["kind"] == "netns"
    procs = []
    shim = sweep.env["kind"] == "loopback" and sweep.env["loss_via"] == "shim" and (p["loss"] or p["hold"] is not None)

    def ns(role):
        return {"namespace": ("mdp-a" if role == "send" else "mdp-b")} if netns else {}

    if v.kind == "iperf":
        proto = variant_name.split("_")[1]
        argv = ["tools/bench/iperf.py", proto, "--out", "{out}", "--profile", "bulk" if sweep.klass == "bulk" else "iops",
                "--size", size, "--duration", D]
        if p["sockbuf"] != "default":
            argv += ["--window", str(p["sockbuf"])]
        if open_loop:
            argv += ["--rate-bps", "{rate_bps:%s}" % fmt_num(pct)]
        return [dict(name="iperf", role="pair driver (server and client)", argv=argv, **ns("send"))]
    if v.kind == "original":
        return [dict(name="resp", role="receiver", argv=["{original_peer}", LOCALHOST, "{port:resp}"]),
                dict(name="req", role="sender, killed when the duration is over",
                     argv=["{original_peer}", LOCALHOST, "{port:req}", LOCALHOST, "{port:resp}"])]

    # mdp_peer, tcp_framed, udp_mmsg, udp_raw: the same flags for the load
    exe = {"mdp": "{mdp_peer}", "native": "{%s}" % ("tcp_framed" if variant_name == "tcp_framed" else "udp_mmsg")}[v.kind]

    seed = ["--seed", str(repeat)] if v.kind == "mdp" else []  # the baselines' sizes and destinations are fixed

    def common(role, name):
        a = [exe, "--listen", "{listen:%s}" % name] + _outputs(name)
        if v.kind == "mdp":
            a += ["--log-level", "warn", "--quiet", "--block-size", fmt_bytes(p["block_size"])]
            cfg = ["checksum=%s" % p["checksum"], "latency_histograms=true", "recovery_histograms=true"]
            if p["max_message_size"] != sw.max_message_size_for(p["block_size"]):
                cfg.append("max_message_size=%d" % p["max_message_size"])
            a += ["--config", ";".join(cfg)]
            if p["sockbuf"] != "default":
                a += ["--sockbuf", str(p["sockbuf"])]
        else:
            a += ["--quiet", "--profile", "bulk" if sweep.klass == "bulk" else "iops"]
            if variant_name == "tcp_framed" and p["tcp_buffer"] != "default":
                a += ["--bufsize", str(p["tcp_buffer"])]
            if variant_name.startswith("udp"):
                chunk = p.get("block_size", 1024)
                a += ["--batch", "1" if variant_name == "udp_raw" else "32", "--chunk", str(chunk)]
                if p["sockbuf"] != "default":
                    a += ["--rcvbuf", str(p["sockbuf"]), "--sndbuf", str(p["sockbuf"])]
        return a

    sources = senders + (1 if p["transfer"] else 0)
    if pat == "bi":
        for me, other in (("a", "b"), ("b", "a")):
            a = common("peer", me) + ["--pattern", "bi", "--dest", "{addr:%s}" % other, "--size", size, "--duration", D,
                                      "--warmup", W] + seed + ["--expect-sources", "1"]
            if p["outstanding"] != "profile":
                a += ["--outstanding", str(p["outstanding"])]
            a += _filter_args(sweep, p, "requester", v)
            procs.append(dict(name=me, role="peer (sends and receives)", argv=a, **ns("send" if me == "a" else "recv")))
        return procs
    rnames = ["resp"] if receivers == 1 else ["resp%d" % (i + 1) for i in range(receivers)]
    snames = ["req"] if senders == 1 else ["req%d" % (i + 1) for i in range(senders)]
    for name in rnames:
        a = common("responder", name) + ["--pattern", pat, "--expect-sources", str(sources)]
        if p["answer_size"] != "same":
            a += ["--answer-size", str(p["answer_size"])]
        a += _filter_args(sweep, p, "responder", v)
        procs.append(dict(name=name, role="receiver" if pat != "reqresp" else "responder", argv=a, **ns("recv")))
    if shim:
        procs.append(dict(name="shim", role="UDP forwarder with seeded loss (tools/udp_shim.py)",
                          argv=["tools/udp_shim.py", "--listen", "{listen:shim}", "--target", "{addr:resp}", "--drop-fwd",
                                fmt_num(p["loss"] / 100), "--drop-rev", fmt_num(p["loss"] / 100), "--seed", str(repeat),
                                "--duration", fmt_num(sweep.duration_s + SHIM_TAIL_S)]
                          + (["--hold-after", fmt_num(sweep.warmup_s + HOLD_AFTER_WARMUP), "--hold-for", fmt_num(p["hold"])] if p["hold"] is not None else [])))  # plain seconds: the shim reads a float
    targets = ["{addr:shim}"] if shim else ["{addr:%s}" % n for n in rnames]
    for name in snames:
        a = common("requester", name) + ["--pattern", pat, "--size", size, "--duration", D, "--warmup", W] + seed
        for t in targets:
            a += ["--dest", t]
        if p["outstanding"] != "profile":
            a += ["--outstanding", str(p["outstanding"])]
        if open_loop:
            if v.kind == "mdp":
                a += ["--rate", "%s%%" % fmt_num(pct), "--reference", "{reference_rate}"]
            else:
                a += ["--rate", "{rate_mps:%s}" % fmt_num(pct)]
        a += _filter_args(sweep, p, "requester", v)
        procs.append(dict(name=name, role="requester" if pat == "reqresp" else "sender", argv=a, **ns("send")))
    if p["transfer"]:
        a = common("sender", "xfer") + ["--pattern", "uni", "--size", str(p["transfer"]), "--duration", D, "--outstanding", "1"] + seed
        for t in targets:
            a += ["--dest", t]
        a += _filter_args(sweep, p, "responder", v)  # the transfer's data meets the same loss as the requests
        procs.append(dict(name="xfer", role="large transfer to the same responder, one message at a time", argv=a, **ns("send")))
    return procs


def drivers(sweep, p):
    out = []
    if p["offered_load"] != "max":
        out.append({"kind": "calibrate", "what": "closed-loop run of the same point and variant: its rate is 100 %"})
    if p["peer_restart"] is not None:
        after = sweep.warmup_s + (sweep.duration_s - sweep.warmup_s) / 3
        out.append({"kind": "restart", "target": "resp", "after_s": round(after, 3), "down_s": p["peer_restart"]})
    if sweep.env["kind"] != "loopback":
        if p["outage"]:
            out.append({"kind": "outage", "after_s": sweep.warmup_s, "down_s": p["outage"],
                        "how": "netem loss 100 % on both ends, then the run's netem again"})
        if p["heterogeneous"] != "none":
            out.append({"kind": "heterogeneous", "recipe": p["heterogeneous"], "what": sw.HETEROGENEOUS[p["heterogeneous"]]})
    return out


def jsonable(x):
    if isinstance(x, tuple):
        return list(x)
    return x


def expand(sweep):
    """Every run of a sweep: repeat-major, then the points in file order, then the variants in file order."""
    runs = []
    points = sweep.points()
    for repeat in range(1, sweep.repeats + 1):
        for value, p in zip(sweep.vary_values, points):
            for variant in sweep.variants:
                v = sw.VARIANTS[variant]
                run = {
                    "id": "%s/%s/%s=%s/r%d" % (sweep.name, variant, sweep.vary_param, json.dumps(jsonable(value)).strip('"'), repeat),
                    "sweep": sweep.name,
                    "class": sweep.klass,
                    "status": sweep.status,
                    "variant": variant,
                    "vary": {sweep.vary_param: jsonable(value)},
                    "repeat": repeat,
                    "seed": repeat,
                    "params": {k: jsonable(x) for k, x in p.items()},
                    "labels": labels_of(sweep, variant),
                    "duration_s": sweep.duration_s,
                    "warmup_s": sweep.warmup_s,
                    "cpu_budget": p["cores"],
                    "build": [a.format(buildtype=p["buildtype"], exe=variant if variant != "udp_raw" else "udp_mmsg")
                              for a in v.build] if v.build else None,
                    "environment": environment(sweep, p),
                    "processes": processes(sweep, p, variant, repeat),
                    "drivers": drivers(sweep, p),
                    "collectors": sweep.collectors,
                    "eligibility": sweep.eligibility,
                    "spread": {"statistic": sweep.spread[0], "limit_percent": sweep.spread[1]},
                }
                runs.append(run)
    return runs


def render(run):
    lines = ["%s  [%s, %s]" % (run["id"], run["class"], run["status"])]
    lines.append("  labels: %s" % (", ".join(run["labels"]) or "-"))
    lines.append("  cpu budget: %s, duration %gs, warm-up %gs, seed %d" % (run["cpu_budget"], run["duration_s"], run["warmup_s"], run["seed"]))
    env = run["environment"]
    lines.append("  environment %s" % env["kind"])
    for key in ("setup", "check", "teardown"):
        for cmd in env[key]:
            lines.append("    %-8s %s" % (key, shlex.join(cmd)))
    for note in env["notes"]:
        lines.append("    note     %s" % note)
    if run["build"]:
        lines.append("  build: %s" % " ".join(run["build"]))
    for d in run["drivers"]:
        lines.append("  driver: %s" % json.dumps(d))
    for pr in run["processes"]:
        ns = (" [in %s]" % pr["namespace"]) if "namespace" in pr else ""
        lines.append("  %s (%s)%s: %s" % (pr["name"], pr["role"], ns, shlex.join(pr["argv"])))
    return "\n".join(lines)


def summary_line(s):
    runs = len(s.vary_values) * len(s.variants) * s.repeats
    return "%-34s %-8s %-21s %-12s %2d points x %d variants x %d repeats = %4d runs" % (
        s.name, s.klass, s.status, s.vary_param, len(s.vary_values), len(s.variants), s.repeats, runs)


def main(argv):
    flags = {a for a in argv if a.startswith("--")}
    files = [a for a in argv if not a.startswith("--")]
    known = {"--dry-run", "--json", "--summary", "--all", "--check"}
    if flags - known or not (flags & {"--dry-run", "--json", "--summary", "--check"}):
        print(__doc__, file=sys.stderr)
        return 2
    errors, sweeps = [], []
    if "--all" in flags:
        sweeps, errors = sw.load_all()
    for f in files:
        try:
            sweeps.append(sw.load(os.path.abspath(f)))
        except sw.SweepError as e:
            errors += e.errors
    for e in errors:
        print(e, file=sys.stderr)
    if errors:
        return 1
    if "--summary" in flags:
        for s in sweeps:
            print(summary_line(s))
    if "--check" in flags:
        total = sum(len(expand(s)) for s in sweeps)
        print("plan: %d sweeps expand to %d runs" % (len(sweeps), total))
    if "--dry-run" in flags:
        for s in sweeps:
            for run in expand(s):
                print(render(run))
                print()
    if "--json" in flags:
        json.dump([run for s in sweeps for run in expand(s)], sys.stdout, indent=1)
        print()
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
