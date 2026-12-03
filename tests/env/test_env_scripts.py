#!/usr/bin/env python3
"""test_env_scripts.py [--update]

The owner-run environment scripts of tools/env, held without root and without changing the host:

  * lint: `bash -n` on every script, shellcheck when it is installed (otherwise a loud SKIPPED line);
  * dry-run listings: every script with --dry-run prints the commands it would run. The listing of each
    scenario is compared with a reviewed file in tests/env/golden/ and, independently of those files, with the exact
    lines the scenario's parameters must produce (loss %, delay, rate, MTU, offloads, buffers). `--update`
    rewrites the golden files for review;
  * check: every script's `check` against canned state (fake `ip`, `tc`, `ethtool`, `sysctl` on PATH and a
    fake /sys, /proc): exit 0 when the state holds, 1 when a parameter differs, 3 when it cannot be read, 2
    for a usage error;
  * safety: no show, check or dry-run reaches a command that changes anything (the fake tools log every call
    that is not a read and the test demands that the log is empty).

Nothing here needs root, a namespace or a network device; the real tools are never reached.
"""
import os
import shutil
import subprocess
import sys
import tempfile
import textwrap

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
ENV = os.path.join(ROOT, "tools", "env")
GOLDEN = os.path.join(HERE, "golden")
UPDATE = "--update" in sys.argv

failures = []


def check(cond, what):
    if not cond:
        failures.append(what)
        print("FAIL:", what)


# ---- fake machine -----------------------------------------------------------------------------------

STUBS = {
    "ip": r'''#!/usr/bin/env bash
echo "ip $*" >> "$FIX/calls.log"
if [ "$1 $2" = "netns list" ]; then cat "$FIX/netns.list" 2>/dev/null; exit 0; fi
if [ "$1 $2" = "netns exec" ]; then export STUB_NS=$3; shift 3; exec "$@"; fi
ns=${STUB_NS:--}
args="$*"
last=${args##* }
case "$args" in
    "-o link show dev "*)
        if [ -r "$FIX/ip/$ns/link-$last" ]; then cat "$FIX/ip/$ns/link-$last"; else echo "Device \"$last\" does not exist." >&2; exit 1; fi ;;
    "-o -4 addr show dev "*) cat "$FIX/ip/$ns/addr-$last" 2>/dev/null || true ;;
    "-o link show master "*) cat "$FIX/ip/$ns/master-$last" 2>/dev/null || true ;;
    "-br addr"* | "-s link show type veth" | "-br addr show dev "*) echo "stub $args" ;;
    *) echo "ip $args" >> "$FIX/mutations.log" ;;
esac
''',
    "tc": r'''#!/usr/bin/env bash
echo "tc $*" >> "$FIX/calls.log"
ns=${STUB_NS:--}
case "$*" in
    "-s qdisc show dev "* | "qdisc show dev "* | "-s qdisc show")
        args="$*"; dev=${args##* }
        if [ -r "$FIX/tc/$ns/$dev" ]; then cat "$FIX/tc/$ns/$dev"; else echo "qdisc noqueue 0: root refcnt 2 "; fi ;;
    *) echo "tc $*" >> "$FIX/mutations.log" ;;
esac
''',
    "ethtool": r'''#!/usr/bin/env bash
echo "ethtool $*" >> "$FIX/calls.log"
ns=${STUB_NS:--}
if [ "$1" = -k ]; then
    if [ -r "$FIX/ethtool/$ns/$2" ]; then cat "$FIX/ethtool/$ns/$2"; else echo "Cannot get device settings: No such device" >&2; exit 71; fi
else
    echo "ethtool $*" >> "$FIX/mutations.log"
fi
''',
    "sysctl": r'''#!/usr/bin/env bash
echo "sysctl $*" >> "$FIX/calls.log"
if [ "$1" = -n ]; then
    if [ -r "$FIX/sysctl/$2" ]; then cat "$FIX/sysctl/$2"; else echo "sysctl: cannot stat /proc/sys/${2//.//}: No such file or directory" >&2; exit 1; fi
else
    echo "sysctl $*" >> "$FIX/mutations.log"
fi
''',
    "id": None,  # the real one
}

ETHTOOL_ON = textwrap.dedent("""\
    Features for DEV:
    scatter-gather: on
    tcp-segmentation-offload: on
    generic-segmentation-offload: on
    generic-receive-offload: on
    large-receive-offload: off [fixed]
    tx-udp-segmentation: off
    """)

PRESENT = "mdp-a (id: 0)\nmdp-b (id: 1)\n"


class Machine:
    """A temporary directory holding the fake tools and the canned state they answer from."""

    def __init__(self):
        self.dir = tempfile.mkdtemp(prefix="envtest-")
        self.fix = os.path.join(self.dir, "fix")
        self.bin = os.path.join(self.dir, "bin")
        self.sys = os.path.join(self.dir, "sys")
        self.proc = os.path.join(self.dir, "proc")
        self.state = os.path.join(self.dir, "state")
        for d in (self.fix, self.bin, self.sys, self.proc, self.state):
            os.makedirs(d)
        for name, body in STUBS.items():
            if body:
                p = os.path.join(self.bin, name)
                with open(p, "w") as f:
                    f.write(body)
                os.chmod(p, 0o755)
        self.put("calls.log", "")

    def put(self, rel, text, base=None):
        p = os.path.join(base or self.fix, rel)
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, "w") as f:
            f.write(text)

    def mutations(self):
        p = os.path.join(self.fix, "mutations.log")
        return open(p).read() if os.path.exists(p) else ""

    def run(self, script, *args):
        env = dict(os.environ)
        env.update(PATH=self.bin + os.pathsep + env["PATH"], FIX=self.fix, MDP_ENV_SYS=self.sys,
                   MDP_ENV_PROC=self.proc, MDP_ENV_STATE=self.state, LC_ALL="C")
        p = subprocess.run([os.path.join(ENV, script), *args], env=env, text=True,
                           stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        return p.returncode, p.stdout

    # canned state ----------------------------------------------------------------------------------
    def netns(self, mtu=1500, up=True, bridge=False):
        self.put("netns.list", PRESENT + ("mdp-sw (id: 2)\n" if bridge else ""))
        for ns, dev, ip, idx in (("mdp-a", "mdp-a0", "10.78.0.1", 2), ("mdp-b", "mdp-b0", "10.78.0.2", 2)):
            flags = "BROADCAST,MULTICAST,UP,LOWER_UP" if up else "BROADCAST,MULTICAST"
            self.put(f"ip/{ns}/link-{dev}",
                     f"{idx}: {dev}@if3: <{flags}> mtu {mtu} qdisc noqueue state UP mode DEFAULT group default qlen 1000\\    link/ether 02:00:00:00:00:01 brd ff:ff:ff:ff:ff:ff link-netns x\n")
            self.put(f"ip/{ns}/addr-{dev}", f"2: {dev}    inet {ip}/24 scope global {dev}\\       valid_lft forever preferred_lft forever\n")
        if bridge:
            self.put("ip/mdp-sw/master-mdp-br",
                     "4: mdp-sa@if5: <BROADCAST,MULTICAST,UP,LOWER_UP> mtu 1500 master mdp-br state UP\n5: mdp-sb@if6: <BROADCAST,MULTICAST,UP,LOWER_UP> mtu 1500 master mdp-br state UP\n")

    def qdisc(self, ns, dev, line):
        self.put(f"tc/{ns}/{dev}", line + "\n Sent 0 bytes 0 pkt (dropped 0, overlimits 0 requeues 0) \n backlog 0b 0p requeues 0\n")

    def ethtool(self, ns, dev, **changes):
        text = ETHTOOL_ON.replace("DEV", dev)
        for k, v in changes.items():
            label = {"gso": "generic-segmentation-offload", "tso": "tcp-segmentation-offload", "gro": "generic-receive-offload",
                     "lro": "large-receive-offload", "udp_gso": "tx-udp-segmentation"}[k]
            text = "\n".join(f"{label}: {v}" if l.startswith(label + ":") else l for l in text.split("\n"))
        self.put(f"ethtool/{ns}/{dev}", text)

    def sysctl(self, key, value):
        self.put(f"sysctl/{key}", value + "\n")

    def cpu(self, governor="performance", profile="performance", ac=True, turbo_off=0, smt=1, isolated="", cpufreq=True,
            siblings=("0,2", "1,3", "0,2", "1,3")):
        s = self.sys
        shutil.rmtree(s, ignore_errors=True)
        self.put("devices/system/cpu/online", "0-3\n", s)
        for c in range(4):
            if cpufreq:
                self.put(f"devices/system/cpu/cpu{c}/cpufreq/scaling_governor", governor + "\n", s)
            self.put(f"devices/system/cpu/cpu{c}/topology/thread_siblings_list", siblings[c] + "\n", s)
        self.put("devices/system/cpu/cpu0/cpufreq/scaling_driver", "intel_pstate\n", s)
        self.put("devices/system/cpu/intel_pstate/no_turbo", f"{turbo_off}\n", s)
        self.put("devices/system/cpu/smt/active", f"{smt}\n", s)
        self.put("devices/system/cpu/isolated", isolated + "\n", s)
        self.put("firmware/acpi/platform_profile", profile + "\n", s)
        self.put("class/power_supply/AC/type", "Mains\n", s)
        self.put("class/power_supply/AC/online", ("1" if ac else "0") + "\n", s)
        self.put("class/power_supply/BAT/type", "Battery\n", s)
        self.put("cmdline", "root=/dev/x ro\n", self.proc)
        self.put("interrupts", "", self.proc)


# ---- lint -------------------------------------------------------------------------------------------

scripts = sorted(f for f in os.listdir(ENV) if f.endswith(".sh"))
check("netns.sh" in scripts and "mtu_netns.sh" in scripts, "scripts present")
for s in scripts:
    r = subprocess.run(["bash", "-n", os.path.join(ENV, s)], capture_output=True, text=True)
    check(r.returncode == 0, f"bash -n {s}: {r.stderr}")
if shutil.which("shellcheck"):
    r = subprocess.run(["shellcheck", "-x", "-P", ENV] + [os.path.join(ENV, s) for s in scripts], capture_output=True, text=True)
    check(r.returncode == 0, "shellcheck:\n" + r.stdout)
else:
    print("SKIPPED: shellcheck is not installed; the scripts were checked with bash -n only", file=sys.stderr)

# ---- dry-run listings -------------------------------------------------------------------------------


def commands(out):
    """The lines that are commands: printed with a leading '+' (run by the script) or for the owner."""
    return [l for l in out.splitlines() if l.startswith("+ ") or l.startswith("run as root: ")]


def fresh():
    m = Machine()
    m.ethtool("mdp-a", "mdp-a0")
    m.ethtool("mdp-b", "mdp-b0")
    m.ethtool("-", "lo", lro="off [fixed]")
    for k, v in (("net.core.rmem_max", "4194304"), ("net.core.wmem_max", "4194304"), ("net.ipv4.udp_mem", "756048\t1008065\t1512096"),
                 ("net.core.busy_poll", "0")):
        m.sysctl(k, v)
    m.cpu(governor="powersave", profile="balanced")
    return m


def present():
    m = fresh()
    m.netns()
    m.qdisc("mdp-a", "mdp-a0", "qdisc netem 8001: root refcnt 2 limit 1000 delay 10ms")
    m.qdisc("mdp-b", "mdp-b0", "qdisc netem 8001: root refcnt 2 limit 1000 delay 10ms")
    m.qdisc("-", "lo", "qdisc netem 8002: root refcnt 2 limit 1000 loss 1%")
    m.put("offload-mdp-a-mdp-a0", "gso=on\ntso=on\ngro=on\nudp-gso=off\n", m.state)
    m.put("offload-host-lo", "gso=on\n", m.state)
    m.put("sysctl-host", "net.core.rmem_max=4194304\nnet.core.wmem_max=4194304\nnet.ipv4.udp_mem=756048 1008065 1512096\n", m.state)
    return m


NA, NB = "mdp-a", "mdp-b"


def tcq(ns, dev, args):
    return f"+ ip netns exec {ns} tc qdisc replace dev {dev} root netem {args}"


def both(args):
    return [tcq(NA, "mdp-a0", args), tcq(NB, "mdp-b0", args)]


def netns_up(mtu, bridge=False):
    ls = ["+ ip netns add mdp-a", "+ ip netns add mdp-b"]
    if not bridge:
        ls += ["+ ip link add mdp-a0 type veth peer name mdp-b0", "+ ip link set mdp-a0 netns mdp-a", "+ ip link set mdp-b0 netns mdp-b"]
    else:
        ls += ["+ ip netns add mdp-sw", "+ ip link add mdp-a0 type veth peer name mdp-sa", "+ ip link add mdp-b0 type veth peer name mdp-sb",
               "+ ip link set mdp-a0 netns mdp-a", "+ ip link set mdp-b0 netns mdp-b", "+ ip link set mdp-sa netns mdp-sw",
               "+ ip link set mdp-sb netns mdp-sw", "+ ip -n mdp-sw link add mdp-br type bridge",
               "+ ip -n mdp-sw link set mdp-sa master mdp-br", "+ ip -n mdp-sw link set mdp-sb master mdp-br"]
    ls += ["+ ip -n mdp-a addr replace 10.78.0.1/24 dev mdp-a0", "+ ip -n mdp-b addr replace 10.78.0.2/24 dev mdp-b0",
           f"+ ip -n mdp-a link set dev mdp-a0 mtu {mtu} up", f"+ ip -n mdp-b link set dev mdp-b0 mtu {mtu} up"]
    if bridge:
        ls += [f"+ ip -n mdp-sw link set dev mdp-sa mtu {mtu} up", f"+ ip -n mdp-sw link set dev mdp-sb mtu {mtu} up",
               f"+ ip -n mdp-sw link set dev mdp-br mtu {mtu} up"]
    ls += ["+ ip -n mdp-a link set dev lo up", "+ ip netns exec mdp-a sysctl -qw net.ipv6.conf.all.disable_ipv6=1",
           "+ ip -n mdp-b link set dev lo up", "+ ip netns exec mdp-b sysctl -qw net.ipv6.conf.all.disable_ipv6=1"]
    return ls


# name, machine, script, args, the exact commands the parameters must give
SCENARIOS = [
    ("netns_up_1500", fresh, "netns.sh", ["up"], netns_up(1500)),
    ("netns_up_576", fresh, "netns.sh", ["--mtu", "576", "up"], netns_up(576)),
    ("netns_up_9000_bridge", fresh, "netns.sh", ["--mtu", "9000", "--bridge", "up"], netns_up(9000, True)),
    ("netns_up_65535", fresh, "netns.sh", ["--mtu", "65535", "up"], netns_up(65535)),
    ("netns_up_present", present, "netns.sh", ["--mtu", "9000", "up"], netns_up(9000)[5:]),
    ("netns_down_present", present, "netns.sh", ["down"], ["+ ip netns del mdp-a", "+ ip netns del mdp-b"]),
    ("netns_down_fresh", fresh, "netns.sh", ["down"], []),
    ("netem_loss_1", fresh, "netem.sh", ["--loss", "1", "up"], both("loss random 1%")),
    ("netem_loss_corr", fresh, "netem.sh", ["--loss", "0.1:25", "up"], both("loss random 0.1% 25%")),
    ("netem_gilbert", fresh, "netem.sh", ["--gilbert", "2:30", "up"], both("loss gemodel 2% 30% 100% 0%")),
    ("netem_gemodel", fresh, "netem.sh", ["--gemodel", "1:20:90:0.5", "up"], both("loss gemodel 1% 20% 90% 0.5%")),
    ("netem_burst_5_4", fresh, "netem.sh", ["--burst-loss", "5:4", "up"], both("loss gemodel 1.3158% 25.0000% 100% 0%")),
    ("netem_delay_jitter", fresh, "netem.sh", ["--delay", "10ms:2ms:25", "up"], both("delay 10ms 2ms 25%")),
    ("netem_rtt_20ms", fresh, "netem.sh", ["--rtt", "20", "up"], both("delay 10ms")),
    ("netem_rtt_0_1ms", fresh, "netem.sh", ["--rtt", "0.1ms", "up"], both("delay 50us")),
    ("netem_rtt_50ms_a", fresh, "netem.sh", ["--on", "a", "--rtt", "50ms", "up"], [tcq(NA, "mdp-a0", "delay 25ms")]),
    ("netem_duplicate", fresh, "netem.sh", ["--duplicate", "2", "up"], both("duplicate 2%")),
    ("netem_reorder", fresh, "netem.sh", ["--delay", "5ms", "--reorder", "25:50", "up"], both("delay 5ms reorder 25% 50%")),
    ("netem_rate_limit", fresh, "netem.sh", ["--rate", "100mbit", "--limit", "500", "up"], both("limit 500 rate 100mbit")),
    ("netem_everything", fresh, "netem.sh",
     ["--rtt", "40ms:1ms", "--loss", "0.5", "--duplicate", "0.1", "--reorder", "10", "--rate", "1gbit", "up"],
     both("delay 20ms 1ms loss random 0.5% duplicate 0.1% reorder 10% rate 1gbit")),
    ("netem_lo", fresh, "netem.sh", ["--on", "lo", "--loss", "3", "up"], ["+ tc qdisc replace dev lo root netem loss random 3%"]),
    ("netem_down_present", present, "netem.sh", ["down"],
     ["+ ip netns exec mdp-a tc qdisc del dev mdp-a0 root", "+ ip netns exec mdp-b tc qdisc del dev mdp-b0 root"]),
    ("netem_down_lo", present, "netem.sh", ["--on", "lo", "down"], ["+ tc qdisc del dev lo root"]),
    ("netem_down_clean", fresh, "netem.sh", ["--on", "lo", "down"], []),
    ("offload_all_off", fresh, "offload.sh", ["--all", "off", "up"],
     ["+ ip netns exec mdp-a ethtool -K mdp-a0 gso off tso off gro off", "+ ip netns exec mdp-b ethtool -K mdp-b0 gso off tso off gro off"]),
    ("offload_gro_on_udp_gso", fresh, "offload.sh", ["--on", "b", "--set", "gro=on", "--set", "udp-gso=on", "up"],
     ["+ ip netns exec mdp-b ethtool -K mdp-b0 gro on tx-udp-segmentation on"]),
    ("offload_lo_lro_fixed", fresh, "offload.sh", ["--on", "lo", "--set", "gso=off", "--set", "lro=off", "up"],
     ["+ ethtool -K lo gso off"]),
    ("offload_down", present, "offload.sh", ["--on", "a", "down"],
     ["+ ip netns exec mdp-a ethtool -K mdp-a0 gso on tso on gro on tx-udp-segmentation off", "+ rm -f " + "STATE/offload-mdp-a-mdp-a0"]),
    ("sysctl_buffers", fresh, "sysctl.sh", ["--buffers", "33554432", "up"],
     ["+ sysctl -w net.core.rmem_max=33554432", "+ sysctl -w net.core.wmem_max=33554432"]),
    ("sysctl_udp_mem_busy", fresh, "sysctl.sh", ["--udp-mem", "1 2  3", "--busy-poll", "50", "--busy-read", "50", "up"],
     ["+ sysctl -w 'net.ipv4.udp_mem=1 2 3'", "+ sysctl -w net.core.busy_poll=50", "+ sysctl -w net.core.busy_read=50"]),
    ("sysctl_ns", fresh, "sysctl.sh", ["--ns", "mdp-a", "--rmem-max", "8388608", "up"],
     ["+ ip netns exec mdp-a sysctl -w net.core.rmem_max=8388608"]),
    ("sysctl_down", present, "sysctl.sh", ["down"],
     ["+ sysctl -w net.core.rmem_max=4194304", "+ sysctl -w net.core.wmem_max=4194304", "+ sysctl -w 'net.ipv4.udp_mem=756048 1008065 1512096'",
      "+ rm -f STATE/sysctl-host"]),
    ("cpu_up", fresh, "cpu.sh", ["--turbo", "off", "--smt", "off", "up"],
     ["run as root: cpupower frequency-set -g performance", "run as root: echo performance | tee /sys/firmware/acpi/platform_profile",
      "run as root: echo 1 | tee /sys/devices/system/cpu/intel_pstate/no_turbo", "run as root: echo off | tee /sys/devices/system/cpu/smt/control"]),
    ("cpu_down", fresh, "cpu.sh", ["--governor", "powersave", "--profile", "balanced", "down"],
     ["run as root: cpupower frequency-set -g powersave", "run as root: echo balanced | tee /sys/firmware/acpi/platform_profile"]),
]

MUTATING = []  # the machines of the scenarios, checked for mutations at the end


def normalise(out, m):
    return out.replace(m.state, "STATE").replace(m.sys, "/sys")


for name, build, script, args, wanted in SCENARIOS:
    m = build()
    MUTATING.append((name, m))
    rc, out = m.run(script, "--dry-run", *args)
    wanted = [w.replace("STATE", m.state) for w in wanted]
    check(rc == 0, f"{name}: exit {rc}: {out}")
    got = commands(out)
    check(got == wanted, f"{name}: the commands differ from the ones the parameters must give\n  got:    {got}\n  wanted: {wanted}")
    golden = os.path.join(GOLDEN, name + ".txt")
    text = "".join(normalise(l, m) + "\n" for l in got)
    if UPDATE:
        with open(golden, "w") as f:
            f.write(text)
    elif not os.path.exists(golden):
        check(False, f"{name}: no golden file {golden} (run with --update and review it)")
    else:
        check(open(golden).read() == text, f"{name}: the listing differs from {golden}")

# the earlier script, kept as it was
m = fresh()
MUTATING.append(("mtu_netns", m))
for mtu in ("1500", "576"):
    rc, out = m.run("mtu_netns.sh", "--dry-run", "--mtu", mtu, "run")
    check(rc == 0 and f"+ ip -n mdp-mtu-snd link set dev mdpv-snd mtu {mtu} up" in out, f"mtu_netns.sh --mtu {mtu} --dry-run run")

# ---- usage errors -----------------------------------------------------------------------------------

m = fresh()
USAGE = [
    ("netem.sh", ["up"]), ("netem.sh", ["--reorder", "5", "--loss", "1", "up"]), ("netem.sh", ["--loss", "101", "up"]),
    ("netem.sh", ["--loss", "1", "--gilbert", "1:2", "up"]), ("netem.sh", ["--delay", "1", "--rtt", "2", "up"]),
    ("netem.sh", ["--rate", "10mb", "up"]), ("netem.sh", ["--bogus", "up"]), ("netem.sh", ["--loss", "1"]),
    ("offload.sh", ["up"]), ("offload.sh", ["--set", "xyz=on", "up"]), ("offload.sh", ["--set", "gso=maybe", "up"]),
    ("sysctl.sh", ["up"]), ("sysctl.sh", ["--rmem-max", "abc", "up"]), ("sysctl.sh", ["check"]),
    ("cpu.sh", ["down"]), ("cpu.sh", ["--turbo", "maybe", "check"]), ("netns.sh", ["--mtu", "65536", "up"]), ("netns.sh", ["--mtu", "10", "up"]),
    ("loopback.sh", ["--bogus", "check"]), ("netns.sh", []),
]
for script, args in USAGE:
    rc, out = m.run(script, "--dry-run", *args)
    check(rc == 2, f"{script} {' '.join(args)}: usage error expected (exit 2), got {rc}: {out}")
MUTATING.append(("usage", m))

# up and down without root and without --dry-run must refuse (skipped when the test itself runs as root)
if os.geteuid() != 0:
    m = fresh()
    for script in ("netns.sh", "netem.sh", "offload.sh", "sysctl.sh"):
        extra = {"netem.sh": ["--loss", "1"], "offload.sh": ["--all", "off"], "sysctl.sh": ["--buffers", "1"]}.get(script, [])
        rc, out = m.run(script, *extra, "up")
        check(rc == 2 and "needs root" in out, f"{script} up without root: {rc} {out}")
    MUTATING.append(("noroot", m))

# ---- check ------------------------------------------------------------------------------------------


def expect_rc(m, want, script, *args, contains=()):
    rc, out = m.run(script, *args)
    label = f"{script} {' '.join(args)}"
    check(rc == want, f"{label}: exit {rc}, expected {want}\n{out}")
    for c in contains:
        check(c in out, f"{label}: output lacks '{c}'\n{out}")
    return out


# netns
m = Machine()
m.netns()
expect_rc(m, 0, "netns.sh", "check", contains=["ok: mdp-a/mdp-a0: MTU (1500)", "ok: mdp-b/mdp-b0: address 10.78.0.2/24"])
expect_rc(m, 1, "netns.sh", "--mtu", "9000", "check", contains=["FAIL: mdp-a/mdp-a0: MTU: 1500, expected 9000"])
m.netns(mtu=576)
expect_rc(m, 0, "netns.sh", "--mtu", "576", "check")
expect_rc(m, 1, "netns.sh", "--bridge", "check", contains=["FAIL: namespace mdp-sw is absent"])
m.netns(up=False)
expect_rc(m, 1, "netns.sh", "check", contains=["FAIL: mdp-a/mdp-a0: link up: no, expected yes"])
m.netns(bridge=True)
expect_rc(m, 0, "netns.sh", "--bridge", "check", contains=["ok: mdp-sw: mdp-sa is a port of mdp-br"])
expect_rc(m, 1, "netns.sh", "check", contains=["exists but --bridge was not given"])
m.put("netns.list", "")
expect_rc(m, 1, "netns.sh", "check", contains=["FAIL: namespace mdp-a is absent"])
m.put("netns.list", PRESENT)
os.remove(os.path.join(m.fix, "ip/mdp-a/link-mdp-a0"))
expect_rc(m, 1, "netns.sh", "check", contains=["FAIL: mdp-a: device mdp-a0 is absent"])
MUTATING.append(("check netns", m))

# netem: the read-back of every parameter
NETEM_CASES = [
    # parameters, tc's line, expected exit
    (["--loss", "1"], "qdisc netem 8001: root refcnt 2 limit 1000 loss 1%", 0),
    (["--loss", "1"], "qdisc netem 8001: root refcnt 2 limit 1000 loss 2%", 1),
    (["--loss", "0.1:25"], "qdisc netem 8001: root refcnt 2 limit 1000 loss 0.1% 25%", 0),
    (["--loss", "0.1:25"], "qdisc netem 8001: root refcnt 2 limit 1000 loss 0.1%", 1),
    (["--loss", "0.1"], "qdisc netem 8001: root refcnt 2 limit 1000 loss 0.0999999%", 0),
    (["--burst-loss", "5:4"], "qdisc netem 8001: root refcnt 2 limit 1000 loss gemodel p 1.31579% r 25% 1-h 100% 1-k 0%", 0),
    (["--burst-loss", "5:4"], "qdisc netem 8001: root refcnt 2 limit 1000 loss gemodel p 2% r 25% 1-h 100% 1-k 0%", 1),
    (["--gilbert", "2:30"], "qdisc netem 8001: root refcnt 2 limit 1000 loss gemodel p 2% r 30% 1-h 100% 1-k 0%", 0),
    (["--gemodel", "1:20:90:0.5"], "qdisc netem 8001: root refcnt 2 limit 1000 loss gemodel p 1% r 20% 1-h 90% 1-k 0.5%", 0),
    (["--delay", "10ms:2ms:25"], "qdisc netem 8001: root refcnt 2 limit 1000 delay 10ms  2ms 25%", 0),
    (["--delay", "10ms:2ms:25"], "qdisc netem 8001: root refcnt 2 limit 1000 delay 10ms  2ms", 1),
    (["--delay", "10ms:2ms"], "qdisc netem 8001: root refcnt 2 limit 1000 delay 10ms  3ms", 1),
    (["--delay", "10"], "qdisc netem 8001: root refcnt 2 limit 1000 delay 10ms", 0),
    (["--delay", "10"], "qdisc netem 8001: root refcnt 2 limit 1000 delay 12ms", 1),
    (["--rtt", "0.1ms"], "qdisc netem 8001: root refcnt 2 limit 1000 delay 50us", 0),
    (["--rtt", "50ms"], "qdisc netem 8001: root refcnt 2 limit 1000 delay 25ms", 0),
    (["--rtt", "50ms"], "qdisc netem 8001: root refcnt 2 limit 1000 delay 50ms", 1),
    (["--duplicate", "1"], "qdisc netem 8001: root refcnt 2 limit 1000 duplicate 1%", 0),
    (["--duplicate", "1"], "qdisc netem 8001: root refcnt 2 limit 1000 duplicate 2%", 1),
    (["--delay", "5ms", "--reorder", "25:50"], "qdisc netem 8001: root refcnt 2 limit 1000 delay 5ms reorder 25% 50%", 0),
    (["--delay", "5ms", "--reorder", "25:50"], "qdisc netem 8001: root refcnt 2 limit 1000 delay 5ms reorder 25%", 1),
    (["--rate", "100mbit"], "qdisc netem 8001: root refcnt 2 limit 1000 rate 100Mbit", 0),
    (["--rate", "100mbit"], "qdisc netem 8001: root refcnt 2 limit 1000 rate 10Mbit", 1),
    (["--rate", "100mbit"], "qdisc netem 8001: root refcnt 2 limit 1000 rate 99Mbit", 1),
    (["--rate", "100mbit"], "qdisc netem 8001: root refcnt 2 limit 1000 rate 100.2Mbit", 0),
    (["--delay", "10"], "qdisc netem 8001: root refcnt 2 limit 1000 delay 10.1ms", 1),
    (["--loss", "1"], "qdisc netem 8001: root refcnt 2 limit 1000 loss 1.05%", 1),
    (["--rate", "1gbit"], "qdisc netem 8001: root refcnt 2 limit 1000 rate 1Gbit", 0),
    (["--rate", "500kbit"], "qdisc netem 8001: root refcnt 2 limit 1000 rate 500Kbit", 0),
    (["--limit", "500", "--loss", "1"], "qdisc netem 8001: root refcnt 2 limit 500 loss 1%", 0),
    (["--limit", "500", "--loss", "1"], "qdisc netem 8001: root refcnt 2 limit 1000 loss 1%", 1),
    (["--loss", "1"], "qdisc netem 8001: root refcnt 2 limit 1000 loss 1% duplicate 1%", 1),
    (["--loss", "1"], "qdisc noqueue 0: root refcnt 2 ", 1),
    (["--rtt", "40ms:1ms", "--loss", "0.5", "--duplicate", "0.1", "--reorder", "10", "--rate", "1gbit"],
     "qdisc netem 8001: root refcnt 2 limit 1000 delay 20ms  1ms loss 0.5% duplicate 0.1% reorder 10% rate 1Gbit", 0),
]
m = Machine()
m.netns()
for params, line, rc in NETEM_CASES:
    for ns, dev in (("mdp-a", "mdp-a0"), ("mdp-b", "mdp-b0")):
        m.qdisc(ns, dev, line)
    expect_rc(m, rc, "netem.sh", *params, "check")
# one end only differs
m.qdisc("mdp-a", "mdp-a0", "qdisc netem 8001: root refcnt 2 limit 1000 loss 1%")
m.qdisc("mdp-b", "mdp-b0", "qdisc netem 8001: root refcnt 2 limit 1000 loss 5%")
expect_rc(m, 1, "netem.sh", "--loss", "1", "check", contains=["ok: mdp-a/mdp-a0: loss 1", "FAIL: mdp-b/mdp-b0: loss is 5, expected 1"])
expect_rc(m, 0, "netem.sh", "--on", "a", "--loss", "1", "check")
# the clean path
m = Machine()
m.netns()
expect_rc(m, 0, "netem.sh", "check", contains=["no netem qdisc"])
expect_rc(m, 0, "netem.sh", "--on", "lo", "check")
m.qdisc("-", "lo", "qdisc netem 8002: root refcnt 2 limit 1000 loss 1%")
expect_rc(m, 1, "netem.sh", "--on", "lo", "check", contains=["FAIL: lo: a netem qdisc is present"])
m.put("netns.list", "")
expect_rc(m, 1, "netem.sh", "check", contains=["namespace absent"])
MUTATING.append(("check netem", m))

# offload
m = Machine()
m.netns()
m.ethtool("mdp-a", "mdp-a0", gso="off", tso="off", gro="off")
m.ethtool("mdp-b", "mdp-b0", gso="off", tso="off", gro="off")
expect_rc(m, 0, "offload.sh", "--all", "off", "check", contains=["ok: mdp-a/mdp-a0: gso off", "ok: mdp-b/mdp-b0: gro off"])
expect_rc(m, 1, "offload.sh", "--all", "on", "check", contains=["FAIL: mdp-a/mdp-a0: gso is off, expected on"])
m.ethtool("mdp-b", "mdp-b0", gso="off", tso="on", gro="off")
expect_rc(m, 1, "offload.sh", "--all", "off", "check", contains=["FAIL: mdp-b/mdp-b0: tso is on, expected off"])
m.ethtool("-", "lo", lro="off [fixed]", gro="on [fixed]")
expect_rc(m, 0, "offload.sh", "--on", "lo", "--set", "lro=off", "check")
expect_rc(m, 1, "offload.sh", "--on", "lo", "--set", "gro=off", "check", contains=["on and fixed, expected off"])
m.put("netns.list", PRESENT + "x (id: 5)\n")
expect_rc(m, 3, "offload.sh", "--on", "x:nodev", "--all", "off", "check", contains=["unavailable (Cannot get device settings"])
expect_rc(m, 0, "offload.sh", "--on", "x:nodev", "--all", "off", "--allow-unavailable", "check")
expect_rc(m, 0, "offload.sh", "--on", "lo", "show", contains=["Features for lo"])
MUTATING.append(("check offload", m))

# sysctl
m = Machine()
m.sysctl("net.core.rmem_max", "33554432")
m.sysctl("net.core.wmem_max", "33554432")
m.sysctl("net.ipv4.udp_mem", "1\t2\t3")
expect_rc(m, 0, "sysctl.sh", "--buffers", "33554432", "check", contains=["ok: net.core.rmem_max (33554432)"])
expect_rc(m, 1, "sysctl.sh", "--buffers", "4194304", "check", contains=["FAIL: net.core.rmem_max: 33554432, expected 4194304"])
expect_rc(m, 0, "sysctl.sh", "--udp-mem", "1 2 3", "check")
expect_rc(m, 1, "sysctl.sh", "--udp-mem", "1 2 4", "check")
expect_rc(m, 3, "sysctl.sh", "--busy-poll", "50", "check", contains=["unavailable ("])
expect_rc(m, 0, "sysctl.sh", "--busy-poll", "50", "--rmem-max", "33554432", "--allow-unavailable", "check")
expect_rc(m, 0, "sysctl.sh", "show", contains=["net.core.rmem_max = 33554432"])
MUTATING.append(("check sysctl", m))

# cpu
m = Machine()
m.cpu()
expect_rc(m, 0, "cpu.sh", "check", contains=["ok: governor performance x4", "ok: platform profile performance", "ok: ac online"])
m.cpu(governor="powersave")
expect_rc(m, 1, "cpu.sh", "check", contains=["FAIL: governor is powersave x4"])
expect_rc(m, 0, "cpu.sh", "--governor", "powersave", "check")
expect_rc(m, 0, "cpu.sh", "--governor", "any", "check")
m.cpu(profile="balanced")
expect_rc(m, 1, "cpu.sh", "check", contains=["FAIL: platform profile is balanced"])
expect_rc(m, 0, "cpu.sh", "--profile", "balanced", "check")
m.cpu(ac=False)
expect_rc(m, 1, "cpu.sh", "check", contains=["FAIL: ac is offline"])
expect_rc(m, 0, "cpu.sh", "--no-ac", "check")
m.cpu(turbo_off=1, smt=0, isolated="2-3")
expect_rc(m, 0, "cpu.sh", "--turbo", "off", "--smt", "off", "--isolated", "2-3", "check")
expect_rc(m, 1, "cpu.sh", "--turbo", "on", "check", contains=["FAIL: turbo: off, expected on"])
expect_rc(m, 1, "cpu.sh", "--smt", "on", "check", contains=["FAIL: smt: off, expected on"])
expect_rc(m, 1, "cpu.sh", "--isolated", "1-2", "check", contains=["FAIL: cpu1 is not in the kernel's isolated set", "ok: cpu2 is isolated"])
expect_rc(m, 1, "cpu.sh", "--sender-cpu", "0", "--receiver-cpu", "2", "check", contains=["hardware-thread siblings"])
expect_rc(m, 0, "cpu.sh", "--sender-cpu", "0", "--receiver-cpu", "1", "check", contains=["ok: cpu0 and cpu1 are on different cores"])
expect_rc(m, 1, "cpu.sh", "--sender-cpu", "1", "--receiver-cpu", "1", "check", contains=["same cpu1"])
expect_rc(m, 1, "cpu.sh", "--sender-cpu", "7", "--receiver-cpu", "1", "check", contains=["cpu7 is not online"])
m.cpu(cpufreq=False)
expect_rc(m, 3, "cpu.sh", "check", contains=["unavailable (cpu0 has no cpufreq/scaling_governor"])
expect_rc(m, 0, "cpu.sh", "--allow-unavailable", "check")
expect_rc(m, 0, "cpu.sh", "show")
MUTATING.append(("check cpu", m))

# loopback
m = Machine()
m.cpu()
m.put("ip/-/link-lo", "1: lo: <LOOPBACK,UP,LOWER_UP> mtu 65536 qdisc noqueue state UNKNOWN mode DEFAULT group default qlen 1000\\    link/loopback 00:00:00:00:00:00 brd 00:00:00:00:00:00\n")
m.ethtool("-", "lo", lro="off [fixed]")
expect_rc(m, 0, "loopback.sh", "check", contains=["ok: lo: MTU (65536)", "ok: lo: root qdisc noqueue", "info: lo offloads"])
expect_rc(m, 1, "loopback.sh", "--mtu", "1500", "check", contains=["FAIL: lo: MTU: 65536, expected 1500"])
m.qdisc("-", "lo", "qdisc netem 8002: root refcnt 2 limit 1000 loss 1%")
expect_rc(m, 1, "loopback.sh", "check", contains=["FAIL: lo: a netem qdisc is on lo"])
m.cpu(governor="powersave")
os.remove(os.path.join(m.fix, "tc/-/lo"))
expect_rc(m, 1, "loopback.sh", "check", contains=["FAIL: cpu.sh check differs"])
expect_rc(m, 0, "loopback.sh", "--governor", "any", "check")
os.remove(os.path.join(m.fix, "ethtool/-/lo"))
expect_rc(m, 3, "loopback.sh", "--governor", "any", "check", contains=["unavailable (Cannot get device settings: No such device): lo: offloads"])
expect_rc(m, 0, "loopback.sh", "--governor", "any", "--allow-unavailable", "check")
expect_rc(m, 0, "loopback.sh", "show")
expect_rc(m, 0, "loopback.sh", "up")
MUTATING.append(("check loopback", m))

# ---- nothing changed anything -----------------------------------------------------------------------

for name, m in MUTATING:
    check(m.mutations() == "", f"{name}: a command that changes the system reached the tools:\n{m.mutations()}")
    shutil.rmtree(m.dir, ignore_errors=True)

if failures:
    print(f"{len(failures)} failure(s)")
    sys.exit(1)
print("env scripts: ok")
