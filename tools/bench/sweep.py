#!/usr/bin/env python3
"""sweep.py FILE...: parse and validate sweep files (TOML, Python's tomllib).

A sweep is one file: variants, ONE varied parameter, everything else pinned, repeats, warm-up, duration, the environment, the
class of the result and the spread two invocations should agree within. The matrix of the benchmark plan is a list of such
files (tools/bench/sweeps/), not a Cartesian product. The format, every key and every rule is in tools/bench/README.md; the
rules are written once, here, and each has a test in tests/bench/test_sweep.py.

The parser is strict: an unknown key is an error, a value is parsed with its unit (sizes `4KiB`, durations `10s`, percentages
`0.1%`) and rejected when it is not of its kind, the varied parameter is exactly one, a pinned parameter is not also varied,
the variants must be buildable and must honour every parameter of the sweep, and the environment must exist (tools/env, or the
loopback with the packet filter or shim). All errors of a file are reported, each with the file, the table and the key.

    sweep.py FILE...        validate; exit 0 when every file is valid, 1 otherwise (the errors are printed)
    sweep.py --list         validate every file of tools/bench/sweeps and print one line each
"""
import os
import re
import subprocess
import sys

try:
    import tomllib
except ImportError:  # Python before 3.11
    sys.exit("sweep.py: needs Python 3.11 or later (tomllib)")

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
SWEEPS = os.path.join(HERE, "sweeps")

CLASSES = ("reqresp", "iops", "bulk")
STATUSES = ("ready", "needs_owner_hardware", "out")
ENVIRONMENTS = ("loopback", "netns", "physical")
PATTERNS = ("uni", "bi", "reqresp")
TOPOLOGIES = ("1:1", "N:1", "1:N", "N:N")
BLOCKS = (1024, 4096, 8192)
MTUS = (576, 1500, 9000, 65536)
VETH_MAX_MTU = 65535  # tools/env/netns.sh
HEADER_BYTES = 56  # the test header every message carries
DATAGRAM_HEADER = 20  # the library's datagram header
IP_UDP_BYTES = 28
IPERF_UDP_MAX = 65507

# The sections of the collectors' document (tools/collect/fields.py); the first three are always taken.
COLLECTORS = ("process", "kernel", "derived", "ss", "perf", "stability", "allocations")
COLLECTORS_REQUIRED = ("process", "kernel", "derived")
COLLECTORS_DEFAULT = ("process", "kernel", "derived", "ss", "perf", "stability")
# What makes a run ineligible when it does not hold (the aggregation flags it).
ELIGIBILITY = ("verdicts", "collectors", "governor", "environment", "clean_tree")
ELIGIBILITY_DEFAULT = ("verdicts", "collectors", "governor", "environment")
SPREAD_STATISTICS = ("range_over_median", "iqr_over_median")

# Named heterogeneous conditions (the per-peer netem recipes a driver applies; peers >= 2, a network environment).
HETEROGENEOUS = {
    "none": "every peer on the same path",
    "rtt_mix": "peer 1 at the native round trip, the others at 10 ms",
    "loss_mix": "peer 1 without loss, the others at 1 % loss",
    "slow_peer": "peer 1 unlimited, the others rate-limited to 100 Mbit/s",
}

TOP_KEYS = {"name", "description", "class", "status", "reason", "needs", "variants", "vary", "pinned", "run", "environment",
            "collectors", "eligibility", "spread", "labels"}
RUN_KEYS = {"repeats", "warmup", "duration"}
ENV_KEYS = {"kind", "loss_via", "description"}
VARY_KEYS = {"parameter", "values"}
COLLECTOR_KEYS = {"list"}
ELIGIBILITY_KEYS = {"require"}
SPREAD_KEYS = {"statistic", "limit"}


class SweepError(Exception):
    """A sweep file is not valid. `errors` are all the problems found, each a full line."""

    def __init__(self, errors):
        self.errors = list(errors)
        super().__init__("\n".join(self.errors))


# ---------------------------------------------------------------------------------------------------------------- units

_BYTE_UNITS = {"": 1, "b": 1, "k": 1024, "kb": 1024, "kib": 1024, "m": 1024 ** 2, "mb": 1024 ** 2, "mib": 1024 ** 2,
               "g": 1024 ** 3, "gb": 1024 ** 3, "gib": 1024 ** 3}
_TIME_UNITS = {"ns": 1e-9, "us": 1e-6, "ms": 1e-3, "s": 1.0, "m": 60.0}


def parse_bytes(v):
    """4096, "4096", "4KiB", "1MiB", "4K" -> bytes (whole numbers only)."""
    if isinstance(v, bool):
        raise ValueError("a size, not a boolean")
    if isinstance(v, int):
        if v < 0:
            raise ValueError("a size is not negative")
        return v
    if not isinstance(v, str):
        raise ValueError("a size is a number of bytes or text such as \"4KiB\"")
    m = re.fullmatch(r"\s*(\d+)\s*([A-Za-z]*)\s*", v)
    if not m or m.group(2).lower() not in _BYTE_UNITS:
        raise ValueError("%r is not a size (N, NKiB, NMiB, NGiB)" % v)
    return int(m.group(1)) * _BYTE_UNITS[m.group(2).lower()]


def parse_seconds(v):
    """10, "10s", "500ms", "0.1ms", "2m" -> seconds (float)."""
    if isinstance(v, bool):
        raise ValueError("a duration, not a boolean")
    if isinstance(v, (int, float)):
        if v < 0:
            raise ValueError("a duration is not negative")
        return float(v)
    if not isinstance(v, str):
        raise ValueError("a duration is a number of seconds or text such as \"10s\"")
    m = re.fullmatch(r"\s*(\d+(?:\.\d+)?)\s*([a-z]*)\s*", v)
    unit = m.group(2) if m else None
    if not m or (unit != "" and unit not in _TIME_UNITS):
        raise ValueError("%r is not a duration (Nns, Nus, Nms, Ns, Nm)" % v)
    return float(m.group(1)) * _TIME_UNITS[unit or "s"]


def parse_percent(v):
    """0.1, "0.1%", "5" -> percent (float)."""
    if isinstance(v, bool):
        raise ValueError("a percentage, not a boolean")
    if isinstance(v, (int, float)):
        out = float(v)
    elif isinstance(v, str):
        m = re.fullmatch(r"\s*(\d+(?:\.\d+)?)\s*%?\s*", v)
        if not m:
            raise ValueError("%r is not a percentage (N or N%%)" % v)
        out = float(m.group(1))
    else:
        raise ValueError("a percentage is a number or text such as \"0.1%\"")
    if out < 0:
        raise ValueError("a percentage is not negative")
    return out


def _int(lo, hi):
    def parse(v):
        if isinstance(v, bool) or not isinstance(v, int):
            raise ValueError("a whole number")
        if not lo <= v <= hi:
            raise ValueError("%d is outside %d..%d" % (v, lo, hi))
        return v
    return parse


def _enum(*names):
    def parse(v):
        if v not in names:
            raise ValueError("%r is not one of %s" % (v, ", ".join(names)))
        return v
    return parse


def _bytes_between(lo, hi):
    def parse(v):
        n = parse_bytes(v)
        if not lo <= n <= hi:
            raise ValueError("%d bytes is outside %d..%d" % (n, lo, hi))
        return n
    return parse


def _or(word, parser):
    def parse(v):
        return word if v == word else parser(v)
    return parse


def _percent_below(limit):
    def parse(v):
        p = parse_percent(v)
        if p >= limit:
            raise ValueError("%g%% is not below %g%%" % (p, limit))
        return p
    return parse


def parse_rtt(v):
    return None if v == "native" else parse_seconds(v)


def parse_burst(v):
    """"none" or "PCT:LEN": mean loss PCT percent, bursts of LEN datagrams on average."""
    if v == "none":
        return None
    m = re.fullmatch(r"\s*(\d+(?:\.\d+)?)%?:(\d+)\s*", v) if isinstance(v, str) else None
    if not m:
        raise ValueError("%r is not \"none\" or \"PCT:LEN\" (for example \"1%%:8\")" % (v,))
    pct, length = float(m.group(1)), int(m.group(2))
    if not 0 < pct <= 50 or length < 1:
        raise ValueError("%r: the mean loss is in (0, 50] percent and the burst at least 1 datagram" % v)
    return (pct, length)


def parse_offered(v):
    if v in ("max", "overload"):
        return v
    p = parse_percent(v)
    if not 0 < p <= 100:
        raise ValueError("an offered load is a percentage in (0, 100], \"max\" or \"overload\"")
    return p


def parse_peer_restart(v):
    return None if v == "none" else parse_seconds(v)


def parse_hold(v):
    return None if v == "none" else parse_seconds(v)


REQUIRED = object()  # a parameter without a default: the file pins it or varies it


def _block(v):
    n = parse_bytes(v)
    if n not in BLOCKS:
        raise ValueError("%d is not a block size (1KiB, 4KiB, 8KiB)" % n)
    return n


# The parameters a sweep can vary or pin: name -> (parser of a value with its unit, default when the file does not pin it, what it
# is). A default of None means "not asked" (native round trip time, no burst loss, no restart).
PARAMS = {
    "pattern": (_enum(*PATTERNS), REQUIRED, "traffic pattern"),
    "size": (_bytes_between(HEADER_BYTES, 1 << 30), REQUIRED, "message size (the request size in reqresp)"),
    "answer_size": (_or("same", _bytes_between(HEADER_BYTES, 1 << 30)), "same", "size of the answers (reqresp, MDP only)"),
    "block_size": (_or("from_mtu", _block), REQUIRED, "payload of a full datagram, or from_mtu (the MTU's network form)"),
    "max_message_size": (_or("max", _bytes_between(1, 1 << 40)), REQUIRED, "largest message, or max (what the block size allows)"),
    "checksum": (_enum("off", "crc32c"), REQUIRED, "datagram checksum mode (MDP)"),
    "buildtype": (_enum("release", "debugoptimized"), REQUIRED, "meson build type of every variant"),
    "mtu": (_int(68, 65536), 65536, "network MTU (the loopback's is 65536)"),
    "loss": (_percent_below(100), 0.0, "packet loss, percent"),
    "rtt": (parse_rtt, None, "round trip time, or native"),
    "peers": (_int(1, 256), 1, "N of the topology"),
    "topology": (_enum(*TOPOLOGIES), "1:1", "who talks to whom"),
    "cores": (_or("unrestricted", _int(1, 1024)), REQUIRED, "CPUs the processes of the run may use together, the same for every variant"),
    "sockbuf": (_or("default", _bytes_between(4096, 1 << 30)), "default", "socket buffers"),
    "outstanding": (_or("profile", _int(1, 1 << 20)), "profile", "requests (messages) open at once"),
    "offered_load": (parse_offered, "max", "percent of the calibrated maximum, max (closed loop) or overload"),
    "offload": (_enum("on", "off"), "on", "GSO/TSO/GRO"),
    "tcp_buffer": (_or("default", _bytes_between(64, 128 * 1024)), "default", "bytes of one read() of the framed TCP baseline"),
    "transfer": (_bytes_between(0, 1 << 40), 0, "one large transfer carried at the same time (0: none)"),
    "duplication": (_percent_below(100), 0.0, "duplicated packets, percent"),
    "reorder": (_percent_below(100), 0.0, "reordered packets, percent"),
    "burst_loss": (parse_burst, None, "burst loss, PCT:LEN, or none"),
    "outage": (parse_seconds, 0.0, "seconds the path is down once"),
    "burst_drop": (_int(0, 1 << 20), 0, "datagrams dropped in one burst, once"),
    "peer_restart": (parse_peer_restart, None, "seconds a killed peer stays down before it is restarted, or none"),
    "hold": (parse_hold, None, "seconds one chosen request is held back (every transmission of it dropped, tools/udp_shim.py), or none; 0 puts the shim on the path and holds nothing"),
    "heterogeneous": (_enum(*HETEROGENEOUS), "none", "per-peer conditions"),
}
# Parameters that describe how the variants are built, not what they do: every variant takes them.
BUILD_PARAMS = ("block_size", "max_message_size", "checksum", "buildtype")


def default_of(name):
    return PARAMS[name][1]


def has_default(name):
    return PARAMS[name][1] is not REQUIRED


# ------------------------------------------------------------------------------------------------------------- variants


class Variant:
    def __init__(self, name, kind, what, supports, labels, fixed=None, max_size=None, patterns=PATTERNS, build=None,
                 build_check=None, shim=False, library_filter=False):
        self.name = name
        self.kind = kind  # mdp | native | iperf | original
        self.what = what
        self.supports = set(supports)  # parameters that may be non-default or varied
        self.labels = tuple(labels)
        self.fixed = fixed or {}  # parameters that have only this value
        self.max_size = max_size
        self.patterns = patterns
        self.build = build  # the command that builds it (argv, from the repository root)
        self.build_check = build_check  # callable(root) -> None or the reason it cannot be built
        self.shim = shim  # loss on loopback through tools/udp_shim.py
        self.library_filter = library_filter  # loss, duplication, reordering ... through the library's filter


COMMON_SUPPORT = {"pattern", "size", "cores", "outstanding", "peers", "topology", "offered_load"}
NETWORK = {"mtu", "loss", "rtt", "offload", "duplication", "reorder", "burst_loss", "outage", "heterogeneous"}
MDP_ONLY = {"answer_size", "transfer", "burst_drop", "peer_restart", "hold", "block_size", "max_message_size", "checksum"}


def _need(*paths):
    def check(root):
        for p in paths:
            if not os.path.exists(os.path.join(root, p)):
                return "%s does not exist" % p
        return None
    return check


def _tag(tag):
    def check(root):
        r = subprocess.run(["git", "-C", root, "rev-parse", "--verify", "--quiet", tag + "^{commit}"], capture_output=True)
        if r.returncode != 0:
            return "there is no git tag %s" % tag
        return None
    return check


def _both(*checks):
    def check(root):
        for c in checks:
            r = c(root)
            if r:
                return r
        return None
    return check


def _native(exe):
    def check(root):
        r = _need("tools/bench/%s.cc" % exe)(root)
        if r:
            return r
        with open(os.path.join(root, "tools/bench/meson.build")) as f:
            if "executable('%s'" % exe not in f.read():
                return "tools/bench/meson.build has no target %s" % exe
        return None
    return check


BENCH_NINJA = ["ninja", "-C", "build/bench-{buildtype}", "tools/bench/{exe}"]

VARIANTS = {v.name: v for v in (
    Variant("original", "original",
            "the preserved original (git tag mdp-original): positional arguments only, 1 KiB datagrams, no reliability, "
            "packets/s as the peer prints them",
            {"cores"}, ("unreliable data", "packets per second only", "not verified"),
            fixed={"size": 1024, "pattern": "uni"}, patterns=("uni",),
            build=["tools/build_original.sh"], build_check=_both(_need("tools/build_original.sh"), _tag("mdp-original"))),
    Variant("unoptimized", "mdp", "this tree as it stands before any optimization, mdp_peer",
            COMMON_SUPPORT | NETWORK | MDP_ONLY | {"sockbuf"}, (),
            build=["tools/bench_build.sh"], build_check=_need("tools/bench_build.sh"), shim=True, library_filter=True),
    Variant("optimized", "mdp", "the tree with the optimizations that measurements kept, mdp_peer (a tag mdp-optimized)",
            COMMON_SUPPORT | NETWORK | MDP_ONLY | {"sockbuf"}, (),
            build=["tools/bench_build.sh"], build_check=_both(_need("tools/bench_build.sh"), _tag("mdp-optimized")),
            shim=True, library_filter=True),
    Variant("tcp_framed", "native", "length-prefixed messages over TCP, one connection per pair (tools/bench/tcp_framed)",
            COMMON_SUPPORT | NETWORK | {"tcp_buffer"}, ("goodput at the receiver",), patterns=("uni", "reqresp"),
            build=BENCH_NINJA, build_check=_native("tcp_framed")),
    Variant("udp_mmsg", "native", "raw UDP with sendmmsg/recvmmsg, 32 datagrams per call, no reliability (tools/bench/udp_mmsg)",
            COMMON_SUPPORT | NETWORK | {"sockbuf"}, ("wire rate", "no reliability"), patterns=("uni", "reqresp"),
            build=BENCH_NINJA, build_check=_native("udp_mmsg"), shim=True),
    Variant("udp_raw", "native", "raw UDP, one datagram per call (udp_mmsg --batch 1), no reliability",
            COMMON_SUPPORT | NETWORK | {"sockbuf"}, ("wire rate", "no reliability"), patterns=("uni", "reqresp"),
            build=BENCH_NINJA, build_check=_native("udp_mmsg"), shim=True),
    Variant("iperf_tcp", "iperf", "iperf2 over TCP (tools/bench/iperf.py)",
            {"size", "cores", "sockbuf"} | NETWORK, ("wire rate", "not verified", "not eligible for goodput claims"),
            patterns=("uni",), build=None, build_check=_need("tools/bench/iperf.py")),
    Variant("iperf_udp", "iperf", "iperf2 over UDP (tools/bench/iperf.py)",
            {"size", "cores", "sockbuf", "offered_load"} | NETWORK, ("wire rate", "not verified", "not eligible for goodput claims"),
            patterns=("uni",), max_size=IPERF_UDP_MAX, build=None, build_check=_need("tools/bench/iperf.py")),
)}
MDP_VARIANTS = tuple(v.name for v in VARIANTS.values() if v.kind == "mdp")


# --------------------------------------------------------------------------------------------------------- the size model


def max_blocks_for(block):
    return 8 * (block - 24)  # include/mdp/config.h


def max_message_size_for(block):
    return max_blocks_for(block) * block


def block_for_mtu(mtu):
    """The block size of the network form an MTU implies: 1 KiB at 1500 and below, 4 KiB above."""
    return 1024 if mtu <= 1500 else 4096


# ----------------------------------------------------------------------------------------------------------------- sweep


class Sweep:
    """A validated sweep. Attributes: path, name, description, klass, status, reason, needs, variants (names), vary_param,
    vary_values, pinned (parsed, only what the file pins), repeats, warmup_s, duration_s, env (dict), collectors,
    eligibility, spread (statistic, limit percent), labels."""

    def points(self):
        """One dict per value of the varied parameter: every parameter resolved (the default where not pinned)."""
        out = []
        for value in self.vary_values:
            p = {k: default_of(k) for k in PARAMS if has_default(k)}
            p.update(self.pinned)
            p[self.vary_param] = value
            p = resolve(p)
            out.append(p)
        return out

    def needs_root(self):
        return needs_root(self.env["kind"], self.vary_param, self.pinned)

    def __repr__(self):
        return "Sweep(%s)" % self.name


def resolve(p):
    """Fills what follows from the others: the block size of a network form, the largest message."""
    p = dict(p)
    if p.get("block_size") == "from_mtu":
        p["block_size"] = block_for_mtu(p["mtu"])
    if "block_size" in p and p.get("max_message_size") == "max":
        p["max_message_size"] = max_message_size_for(p["block_size"])
    return p


def needs_root(kind, vary, pinned):
    """True when running the sweep needs something only the owner can set up (namespaces, netem, offloads, sysctl)."""
    if kind != "loopback":
        return True
    names = {vary} | {k for k, v in pinned.items() if v != default_of(k)}
    return bool(names & {"rtt", "offload", "heterogeneous", "sockbuf"})


def variant_problem(name, root=ROOT):
    """None when the variant can be built (its script and its target exist, its tag is there), else the reason."""
    v = VARIANTS[name]
    return v.build_check(root) if v.build_check else None


def _table(raw, key, errors, where, allowed):
    t = raw.get(key)
    if t is None:
        return None
    if not isinstance(t, dict):
        errors.append("%s: [%s]: a table is expected" % (where, key))
        return None
    for k in t:
        if k not in allowed:
            errors.append("%s: [%s] %s: unknown key (known: %s)" % (where, key, k, ", ".join(sorted(allowed))))
    return t


def load(path, root=ROOT):
    """Parses and validates one file. Raises SweepError (all the problems of the file) or returns a Sweep."""
    where = os.path.relpath(path, root) if os.path.isabs(path) and path.startswith(root) else path
    try:
        with open(path, "rb") as f:
            raw = tomllib.load(f)
    except tomllib.TOMLDecodeError as e:
        raise SweepError(["%s: not valid TOML: %s" % (where, e)])
    except OSError as e:
        raise SweepError(["%s: cannot be read: %s" % (where, e)])
    return validate(raw, where, root, stem=os.path.splitext(os.path.basename(path))[0])


def validate(raw, where="<sweep>", root=ROOT, stem=None):
    errors = []
    s = Sweep()
    s.path = where
    for k in raw:
        if k not in TOP_KEYS:
            errors.append("%s: %s: unknown key (known: %s)" % (where, k, ", ".join(sorted(TOP_KEYS))))

    def get(key, kind, required=True):
        v = raw.get(key)
        if v is None:
            if required:
                errors.append("%s: %s: required" % (where, key))
            return None
        if not isinstance(v, kind):
            errors.append("%s: %s: expected %s" % (where, key, kind.__name__))
            return None
        return v

    s.name = get("name", str)
    if s.name is not None and not re.fullmatch(r"[a-z0-9][a-z0-9_]*", s.name):
        errors.append("%s: name: %r is not lower-case words with underscores" % (where, s.name))
    if s.name is not None and stem is not None and s.name != stem:
        errors.append("%s: name: %r must be the file name %r" % (where, s.name, stem))
    s.description = get("description", str)
    s.klass = get("class", str)
    if s.klass is not None and s.klass not in CLASSES:
        errors.append("%s: class: %r is not one of %s" % (where, s.klass, ", ".join(CLASSES)))
    s.status = get("status", str)
    if s.status is not None and s.status not in STATUSES:
        errors.append("%s: status: %r is not one of %s" % (where, s.status, ", ".join(STATUSES)))
    s.reason = raw.get("reason", "")
    if not isinstance(s.reason, str):
        errors.append("%s: reason: expected text" % where)
        s.reason = ""
    s.needs = raw.get("needs", [])
    if not isinstance(s.needs, list) or not all(isinstance(x, str) and re.fullmatch(r"O-\d+", x) for x in s.needs):
        errors.append("%s: needs: expected a list of owner-ledger ids such as \"O-067\"" % where)
        s.needs = []
    s.labels = raw.get("labels", [])
    if not isinstance(s.labels, list) or not all(isinstance(x, str) for x in s.labels):
        errors.append("%s: labels: expected a list of text" % where)
        s.labels = []

    # --- variants
    s.variants = raw.get("variants")
    if not isinstance(s.variants, list) or not s.variants or not all(isinstance(x, str) for x in s.variants):
        errors.append("%s: variants: required, a non-empty list of names (%s)" % (where, ", ".join(VARIANTS)))
        s.variants = []
    else:
        seen = set()
        for name in s.variants:
            if name not in VARIANTS:
                errors.append("%s: variants: unknown variant %r (known: %s)" % (where, name, ", ".join(VARIANTS)))
            elif name in seen:
                errors.append("%s: variants: %r listed twice" % (where, name))
            else:
                problem = variant_problem(name, root)
                if problem:
                    errors.append("%s: variants: %r cannot be built: %s" % (where, name, problem))
            seen.add(name)
    known_variants = [VARIANTS[n] for n in s.variants if n in VARIANTS]

    # --- vary
    vary = _table(raw, "vary", errors, where, VARY_KEYS)
    s.vary_param, s.vary_values = None, []
    if vary is None:
        if "vary" not in raw:
            errors.append("%s: [vary]: required (parameter and values)" % where)
    else:
        param = vary.get("parameter")
        if isinstance(param, list):
            errors.append("%s: [vary] parameter: exactly one parameter is varied, got a list" % where)
        elif param not in PARAMS:
            errors.append("%s: [vary] parameter: %r is not a parameter (known: %s)" % (where, param, ", ".join(PARAMS)))
        else:
            s.vary_param = param
            values = vary.get("values")
            if not isinstance(values, list) or len(values) < 2:
                errors.append("%s: [vary] values: a list of at least two values" % where)
            else:
                parsed = []
                for raw_v in values:
                    try:
                        parsed.append(PARAMS[param][0](raw_v))
                    except ValueError as e:
                        errors.append("%s: [vary] values: %s: %s" % (where, param, e))
                if len(set(map(repr, parsed))) != len(parsed):
                    errors.append("%s: [vary] values: a value is listed twice" % where)
                s.vary_values = parsed

    # --- pinned
    pinned_raw = raw.get("pinned")
    s.pinned = {}
    if not isinstance(pinned_raw, dict):
        errors.append("%s: [pinned]: required (everything that is not varied and has no default)" % where)
        pinned_raw = {}
    for k, v in pinned_raw.items():
        if k not in PARAMS:
            errors.append("%s: [pinned] %s: not a parameter (known: %s)" % (where, k, ", ".join(PARAMS)))
        elif k == s.vary_param:
            errors.append("%s: [pinned] %s: this is the varied parameter; exactly one parameter varies" % (where, k))
        else:
            try:
                s.pinned[k] = PARAMS[k][0](v)
            except ValueError as e:
                errors.append("%s: [pinned] %s: %s" % (where, k, e))
    needed = ["pattern", "size", "cores", "buildtype"]
    if s.klass == "reqresp":
        needed.append("outstanding")
    if any(v.kind == "mdp" for v in known_variants):
        needed += ["block_size", "max_message_size", "checksum"]
    for k in needed:
        if k != s.vary_param and k not in pinned_raw and s.vary_param is not None:
            errors.append("%s: [pinned] %s: required (every parameter without a default is pinned or varied)" % (where, k))
    if s.pinned.get("block_size") == "from_mtu" or (s.vary_param == "block_size"):
        if s.vary_param != "mtu" and s.pinned.get("block_size") == "from_mtu":
            errors.append("%s: [pinned] block_size: from_mtu follows the MTU, so it needs the MTU to be the varied parameter" % where)

    # --- run
    run = _table(raw, "run", errors, where, RUN_KEYS)
    s.repeats = s.warmup_s = s.duration_s = None
    if run is None:
        errors.append("%s: [run]: required (repeats, warmup, duration)" % where)
    else:
        for k in RUN_KEYS:
            if k not in run:
                errors.append("%s: [run] %s: required" % (where, k))
        r = run.get("repeats")
        if r is not None:
            if isinstance(r, bool) or not isinstance(r, int) or r < 3:
                errors.append("%s: [run] repeats: a whole number of at least 3 (a spread needs repeats)" % where)
            else:
                s.repeats = r
        for key, attr in (("warmup", "warmup_s"), ("duration", "duration_s")):
            if key in run:
                try:
                    setattr(s, attr, parse_seconds(run[key]))
                except ValueError as e:
                    errors.append("%s: [run] %s: %s" % (where, key, e))
        if s.duration_s is not None and s.duration_s <= 0:
            errors.append("%s: [run] duration: must be positive" % where)
        if s.warmup_s is not None and s.duration_s is not None and s.duration_s > 0 and s.warmup_s >= s.duration_s:
            errors.append("%s: [run] warmup: %gs is not shorter than the duration %gs" % (where, s.warmup_s, s.duration_s))

    # --- environment
    env = _table(raw, "environment", errors, where, ENV_KEYS)
    s.env = {"kind": None, "loss_via": None, "description": ""}
    if env is None:
        errors.append("%s: [environment]: required (kind = loopback | netns | physical)" % where)
    else:
        kind = env.get("kind")
        if kind not in ENVIRONMENTS:
            errors.append("%s: [environment] kind: %r is not one of %s" % (where, kind, ", ".join(ENVIRONMENTS)))
        else:
            s.env["kind"] = kind
        via = env.get("loss_via")
        if via is not None and via not in ("library", "shim"):
            errors.append("%s: [environment] loss_via: %r is not library or shim" % (where, via))
        elif via is not None and kind != "loopback":
            errors.append("%s: [environment] loss_via: only the loopback has a filter or shim; %s uses netem" % (where, kind))
        s.env["loss_via"] = via
        s.env["description"] = env.get("description", "")
        if kind == "physical" and not s.env["description"]:
            errors.append("%s: [environment] description: required for physical (which hosts and NICs)" % where)

    # --- collectors, eligibility, spread
    coll = _table(raw, "collectors", errors, where, COLLECTOR_KEYS)
    s.collectors = list(COLLECTORS_DEFAULT)
    if coll is not None:
        lst = coll.get("list")
        if not isinstance(lst, list) or not all(x in COLLECTORS for x in lst):
            errors.append("%s: [collectors] list: a list of %s" % (where, ", ".join(COLLECTORS)))
        else:
            missing = [c for c in COLLECTORS_REQUIRED if c not in lst]
            if missing:
                errors.append("%s: [collectors] list: %s always taken, missing from the list" % (where, ", ".join(missing)))
            s.collectors = list(lst)
    elig = _table(raw, "eligibility", errors, where, ELIGIBILITY_KEYS)
    s.eligibility = list(ELIGIBILITY_DEFAULT)
    if elig is not None:
        lst = elig.get("require")
        if not isinstance(lst, list) or not all(x in ELIGIBILITY for x in lst):
            errors.append("%s: [eligibility] require: a list of %s" % (where, ", ".join(ELIGIBILITY)))
        elif "verdicts" not in lst:
            errors.append("%s: [eligibility] require: the verdicts of a run are always required" % where)
        else:
            s.eligibility = list(lst)
    spread = _table(raw, "spread", errors, where, SPREAD_KEYS)
    s.spread = None
    if spread is None:
        errors.append("%s: [spread]: required (statistic and limit: what two invocations agree within)" % where)
    else:
        stat = spread.get("statistic")
        if stat not in SPREAD_STATISTICS:
            errors.append("%s: [spread] statistic: %r is not one of %s" % (where, stat, ", ".join(SPREAD_STATISTICS)))
        try:
            limit = parse_percent(spread.get("limit"))
            if not 0 < limit <= 100:
                raise ValueError("a percentage in (0, 100]")
        except ValueError as e:
            errors.append("%s: [spread] limit: %s" % (where, e))
            limit = None
        if stat in SPREAD_STATISTICS and limit is not None:
            s.spread = (stat, limit)

    # --- cross rules (only when the parts above parsed)
    if not errors:
        _cross(s, known_variants, errors, where)
    if errors:
        raise SweepError(errors)
    return s


def _cross(s, variants, errors, where):
    """Rules that read several keys. Every one is a line of the format's description."""
    # status
    if s.status in ("needs_owner_hardware", "out") and not s.reason:
        errors.append("%s: reason: required when status is %s" % (where, s.status))
    if s.status == "needs_owner_hardware" and not s.needs:
        errors.append("%s: needs: required when status is needs_owner_hardware (the owner-ledger ids of what is needed)" % where)
    root_needed = s.needs_root()
    if s.status == "ready" and root_needed:
        errors.append("%s: status: ready, but %s needs what only the owner can set up (netns, netem, offloads or sysctl)"
                      % (where, "environment " + s.env["kind"] if s.env["kind"] != "loopback" else "the varied or pinned parameters"))
    if s.status == "needs_owner_hardware" and not root_needed:
        errors.append("%s: status: needs_owner_hardware, but nothing in it needs more than the loopback" % where)

    if s.klass == "reqresp" and "pattern" in (s.vary_param,):
        errors.append("%s: [vary] parameter: pattern cannot vary in class reqresp (the class is the pattern)" % where)

    kind = s.env["kind"]
    points = s.points()
    seen_msgs = set()

    def err(msg):
        if msg not in seen_msgs:
            seen_msgs.add(msg)
            errors.append("%s: %s" % (where, msg))

    needs_filter_via = False
    for p in points:
        tag = "%s=%s" % (s.vary_param, p[s.vary_param])
        pat, size = p["pattern"], p["size"]
        # class
        if s.klass == "reqresp" and pat != "reqresp":
            err("[pinned] pattern: class reqresp needs pattern reqresp, got %s" % pat)
        if s.klass in ("iops", "bulk") and pat == "reqresp":
            err("[pinned] pattern: class %s is one-way (uni or bi); request/response is its own class" % s.klass)
        if s.klass == "iops" and size > 1024:
            err("size: class iops is 64 B to 1 KiB, got %d at %s" % (size, tag))
        if s.klass == "bulk" and size < 1024 * 1024:
            err("size: class bulk is 1 MiB and up, got %d at %s" % (size, tag))
        # answers and transfers
        if p["answer_size"] != "same" and pat != "reqresp":
            err("answer_size: only the pattern reqresp has answers (at %s)" % tag)
        if p["transfer"] and pat != "reqresp":
            err("transfer: a large transfer alongside the requests needs the pattern reqresp (at %s)" % tag)
        # topology
        if p["topology"] == "1:1" and p["peers"] != 1 and s.vary_param != "topology":
            err("peers: topology 1:1 has one peer, got %d at %s (use N:1, 1:N or N:N)" % (p["peers"], tag))
        if s.vary_param == "peers" and p["topology"] == "1:1":
            err("topology: the number of peers is varied, so the topology must have an N (N:1, 1:N or N:N), not 1:1")
        if pat == "bi" and p["topology"] != "1:1":
            err("topology: the pattern bi is for the pair 1:1, got %s" % p["topology"])
        if p["heterogeneous"] != "none" and p["peers"] < 2:
            err("heterogeneous: per-peer conditions need peers of at least 2 (at %s)" % tag)
        if p["heterogeneous"] != "none" and kind == "loopback":
            err("heterogeneous: per-peer conditions need netem on a network environment, not the loopback")
        # sizes against the block size
        if "block_size" in p:
            block = p["block_size"]
            limit = p["max_message_size"] if p.get("max_message_size") not in (None, "max") else max_message_size_for(block)
            if p.get("max_message_size") not in (None, "max") and p["max_message_size"] > max_message_size_for(block):
                err("max_message_size: %d is above the %d that %d-byte blocks carry" % (p["max_message_size"], max_message_size_for(block), block))
            for what, v in (("size", size), ("answer_size", p["answer_size"]), ("transfer", p["transfer"])):
                if v not in ("same", 0) and v > limit:
                    err("%s: %d bytes is above the largest message %d (block size %d, max_message_size) at %s"
                        % (what, v, limit, block, tag))
            if p["mtu"] < block + DATAGRAM_HEADER + IP_UDP_BYTES:
                err("block_size: a %d-byte block does not fit MTU %d (a datagram is block + %d + %d)"
                    % (block, p["mtu"], DATAGRAM_HEADER, IP_UDP_BYTES))
        # network
        if p["reorder"] and kind != "loopback" and p["rtt"] is None:
            err("reorder: netem reorders only packets that skip a delay; give rtt a value (at %s)" % tag)
        if p["loss"] and p["burst_loss"]:
            err("burst_loss: loss and burst_loss are two loss models; use one (at %s)" % tag)
        if kind == "loopback":
            if p["rtt"] is not None:
                err("rtt: the loopback has no round trip time to set; use environment netns")
            if p["offload"] != "on":
                err("offload: offloads of the loopback are not part of a sweep; use environment netns")
            if p["mtu"] != 65536 and "loopback-only" not in s.labels:
                err("labels: an MTU other than 65536 on the loopback is a network form that only the block size reproduces; "
                    "the file must carry the label loopback-only")
            if s.vary_param == "mtu":
                err("[vary] parameter: the loopback's MTU cannot be varied; use environment netns, or pin a network form with block_size")
            impaired = p["loss"] or p["duplication"] or p["reorder"] or p["burst_loss"] or p["outage"] or p["burst_drop"] or p["hold"] is not None
            if impaired:
                needs_filter_via = True
        else:
            if "mtu" not in s.pinned and s.vary_param != "mtu":
                err("[pinned] mtu: required in a network environment (a veth or a physical link has the MTU the sweep names)")
            elif p["mtu"] > VETH_MAX_MTU and kind == "netns":
                err("mtu: %d is above what a veth can carry (%d); 65536 is the loopback's" % (p["mtu"], VETH_MAX_MTU))
            if kind == "physical" and p["mtu"] not in (1500, 9000):
                err("mtu: a physical link is at 1500 or 9000, got %d" % p["mtu"])
        if "loopback-only" in s.labels and kind != "loopback":
            err("labels: loopback-only on an environment that is not the loopback")
        if p["burst_drop"] and kind != "loopback":
            err("burst_drop: one burst is dropped by the library's filter (mdp_peer --script), a loopback condition")
        if p["hold"] is not None:
            if kind != "loopback" or s.env["loss_via"] != "shim":
                err("hold: one request is held back by tools/udp_shim.py, a loopback condition: environment loopback with loss_via = shim")
            if pat != "reqresp" or p["topology"] != "1:1":
                err("hold: the shim holds one request of one pair: pattern reqresp, topology 1:1")
        # variants
        for v in variants:
            if pat not in v.patterns:
                err("variants: %s does not do the pattern %s" % (v.name, pat))
            for name, value in p.items():
                if name in v.fixed:
                    if value != v.fixed[name]:
                        err("variants: %s has only %s = %s, the sweep has %s at %s" % (v.name, name, v.fixed[name], value, tag))
                elif name in PARAMS and has_default(name) and name not in v.supports and name not in BUILD_PARAMS:
                    if value != default_of(name):
                        err("variants: %s does not honour %s (%s at %s)" % (v.name, name, value, tag))
            if v.max_size and size > v.max_size:
                err("variants: %s sends at most %d bytes per message, got %d at %s" % (v.name, v.max_size, size, tag))
            if kind == "loopback" and (p["duplication"] or p["reorder"] or p["burst_loss"] or p["outage"]) and not v.library_filter:
                err("variants: %s cannot take duplication, reordering, burst loss or an outage on the loopback "
                    "(only the library's filter does); use environment netns" % v.name)
            if kind == "loopback" and p["loss"]:
                via = s.env["loss_via"]
                if via == "library" and not v.library_filter:
                    err("variants: %s cannot take loss through the library's filter; loss_via = shim (UDP) or environment netns" % v.name)
                if via == "shim" and not (v.shim or v.library_filter):
                    err("variants: %s cannot take loss through the shim; use environment netns" % v.name)
                if via == "shim" and p["topology"] != "1:1":
                    err("variants: the shim forwards one pair; loss through it needs topology 1:1")
            if kind == "loopback" and v.kind == "iperf" and p["loss"]:
                err("variants: %s cannot take loss on the loopback" % v.name)
    if kind == "loopback" and needs_filter_via and s.env["loss_via"] is None:
        errors.append("%s: [environment] loss_via: loss, duplication, reordering, bursts or an outage on the loopback need "
                      "loss_via = library (mdp_peer's filter) or shim (tools/udp_shim.py)" % where)
    # the environment exists
    scripts = {"loopback": ("loopback.sh", "cpu.sh"), "netns": ("netns.sh", "netem.sh", "offload.sh", "sysctl.sh", "cpu.sh"),
               "physical": ("cpu.sh",)}[kind]
    for script in scripts:
        if not os.path.exists(os.path.join(ROOT, "tools", "env", script)):
            errors.append("%s: [environment] kind: tools/env/%s does not exist" % (where, script))
    if kind == "loopback" and s.env["loss_via"] == "shim" and not os.path.exists(os.path.join(ROOT, "tools", "udp_shim.py")):
        errors.append("%s: [environment] loss_via: tools/udp_shim.py does not exist" % where)
    # every sweep of a class keeps its own axis: nothing to check inside a file (one class), see report.py
    return errors


def sweep_files():
    return sorted(os.path.join(SWEEPS, f) for f in os.listdir(SWEEPS) if f.endswith(".toml") and f != "matrix.toml")


def load_all(root=ROOT):
    """Every committed sweep file, validated. Returns (sweeps, errors)."""
    sweeps, errors = [], []
    for path in sweep_files():
        try:
            sweeps.append(load(path, root))
        except SweepError as e:
            errors += e.errors
    return sweeps, errors


def main(argv):
    if argv and argv[0] == "--list":
        sweeps, errors = load_all()
        for s in sweeps:
            print("%-34s %-8s %-21s vary %s (%d values) variants %s" % (s.name, s.klass, s.status, s.vary_param,
                                                                         len(s.vary_values), ",".join(s.variants)))
        for e in errors:
            print(e, file=sys.stderr)
        return 1 if errors else 0
    if not argv or argv[0] in ("-h", "--help"):
        print(__doc__)
        return 0 if argv else 2
    rc = 0
    for path in argv:
        try:
            s = load(os.path.abspath(path))
            print("%s: valid (%s, %s, %d points)" % (path, s.klass, s.status, len(s.vary_values)))
        except SweepError as e:
            rc = 1
            for line in e.errors:
                print(line, file=sys.stderr)
    return rc


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
