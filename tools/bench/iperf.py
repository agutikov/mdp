#!/usr/bin/env python3
"""iperf.py: iperf2 as a baseline, on loopback, with the summary, statistics, series and verdicts of mdp_peer.

  iperf.py --version                              the iperf2 found, or `unavailable (reason)` and exit status 3
  iperf.py {tcp|udp} --out DIR [--size N] [--count N | --duration T] [--rate R] [--window W] [--profile iops|bulk]
                      [--peer MDP_PEER]           run a server and a client, write DIR/run.json and DIR/series.csv (the run record)

iperf2 is looked for as `iperf` in PATH and must say `iperf version 2.x`; iperf3 is not iperf2 (another protocol and another
output) and is refused. When there is none, or when it fails, the tool says so and writes nothing: a number is never made up.

What the numbers are. iperf does not fill the data with a pattern, does not check it and does not number its messages, so
the run is **not verified**: `verify` is false, the verdicts integrity and unique_delivery are unavailable, the run is not
eligible for goodput claims, and every rate is labelled `wire rate` (the summary's `primary_label`). A "message" is one
write of `--size` bytes (`-l`; in UDP a datagram, so at most 65507: a larger size is cut to that and the summary's `size_spec` says what was sent): the counts of messages are the bytes iperf reported over that size (TCP), or the datagrams
its server counted (UDP, whose server also reports the datagrams lost). The server's figures are the receiver's, the client's
the sender's; the CPU is that of each process (wait4). `loss_accounting` is vacuous here (no message is accounted), and the
datagrams iperf's UDP server counted lost are in `tx_packets` against `rx_packets`. The version of iperf is recorded in the
fingerprint (`tools`) and in each summary's `library_config`.

The data line parsed is the CSV of `iperf -y C` (timestamp, source, source port, destination, destination port, id,
interval, bytes, bits per second; the UDP server line adds jitter in ms, datagrams lost, datagrams in all, loss percent,
out of order).
"""
import argparse
import csv
import json
import os
import re
import resource
import shutil
import socket
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(ROOT, "tools"))
sys.path.insert(0, os.path.join(ROOT, "tests"))
import schema_defaults  # noqa: E402

PEER_SCHEMA = os.path.join(ROOT, "docs", "peer-summary-schema.json")
STATS_SCHEMA = os.path.join(ROOT, "docs", "stats-schema.json")
VERDICT_SCHEMA = os.path.join(ROOT, "docs", "verdict-schema.json")
LOCAL = "127.0.0.1"


class Unavailable(Exception):
    """iperf2 cannot be used here; the message is the reason."""


def find():
    """(path, version text) of iperf2, or raises Unavailable(reason)."""
    path = shutil.which("iperf")
    if path is None:
        raise Unavailable("no `iperf` in PATH")
    try:
        p = subprocess.run([path, "--version"], capture_output=True, text=True, timeout=10)
    except (OSError, subprocess.TimeoutExpired) as e:
        raise Unavailable("%s --version failed: %s" % (path, e))
    text = (p.stdout + p.stderr).strip().splitlines()
    m = re.match(r"iperf version (\d+)\.(\d+)(\.\d+)?", text[0]) if text else None
    if not m:
        raise Unavailable("%s does not say `iperf version N`: %r" % (path, text[:1]))
    if int(m.group(1)) != 2:
        raise Unavailable("%s is version %s.%s, not iperf2" % (path, m.group(1), m.group(2)))
    return path, text[0]


def size_text(n):
    return "%d" % n


UDP_MAX_PAYLOAD = 65507  # the largest UDP datagram over IPv4; iperf cannot send a larger "message" in UDP mode


def server_command(path, proto, port, size):
    cmd = [path, "-s", "-p", str(port), "-y", "C", "-f", "B", "-B", LOCAL]
    if proto == "udp":
        cmd += ["-u", "-l", size_text(size)]  # a server buffer smaller than the datagram truncates it
    return cmd


def client_command(path, proto, port, size, count, duration_s, rate_bps, window):
    cmd = [path, "-c", LOCAL, "-p", str(port), "-y", "C", "-f", "B", "-l", size_text(size)]
    if proto == "udp":
        cmd += ["-u", "-b", str(int(rate_bps))]
    else:
        cmd.append("-N")  # TCP_NODELAY, as tcp_framed's default
    if window:
        cmd += ["-w", str(window)]
    if count:
        cmd += ["-n", str(int(count) * int(size))]  # bytes: count messages of `size`
    else:
        cmd += ["-t", "%g" % duration_s]
    return cmd


def parse_csv(text):
    """The data lines of `iperf -y C` output: a list of dicts. Lines that are not data (warnings) are skipped."""
    out = []
    for row in csv.reader(text.splitlines()):
        if len(row) < 9 or not re.fullmatch(r"\d{14}", row[0]):
            continue
        try:
            span = row[6].split("-")
            d = {"src": row[1], "sport": int(row[2]), "dst": row[3], "dport": int(row[4]), "id": int(row[5]),
                 "start_s": float(span[0]), "end_s": float(span[1]), "bytes": int(row[7]), "bits_per_s": int(row[8])}
            if len(row) >= 14:
                d.update({"jitter_ms": float(row[9]) if row[9] not in ("-nan", "nan") else None, "lost": int(row[10]),
                          "total": int(row[11]), "out_of_order": int(row[13])})
        except (ValueError, IndexError):
            continue
        out.append(d)
    return out


def summary_line(lines):
    """The final line of a run: the last data line that spans the whole transfer (a zero start)."""
    whole = [l for l in lines if l["start_s"] == 0.0]
    return whole[-1] if whole else None


def free_port():
    s = socket.socket()
    s.bind((LOCAL, 0))
    port = s.getsockname()[1]
    s.close()
    return port


def read_file(path):
    with open(path, errors="replace") as f:
        return f.read()


def run_iperf(proto, size, count=0, duration_s=2.0, rate_bps=10e9, window=0, port=None, attach=None):
    """Runs a server and a client on loopback. Returns a dict with the parsed server and client lines, the CPU of each process
    (wait4), the version, and the command lines. Raises Unavailable when iperf2 is not there, RuntimeError when a run failed."""
    path, version = find()
    if proto == "udp":
        size = min(size, UDP_MAX_PAYLOAD)
    port = port or free_port()
    scmd = server_command(path, proto, port, size)
    ccmd = client_command(path, proto, port, size, count, duration_s, rate_bps, window)
    work = tempfile.mkdtemp(prefix="iperf_")
    files = {n: os.path.join(work, n) for n in ("server.out", "server.err", "client.out", "client.err")}
    with open(files["server.out"], "w") as so, open(files["server.err"], "w") as se:
        srv = subprocess.Popen(scmd, stdout=so, stderr=se)
    if attach:
        attach("receiver", srv.pid)
    time.sleep(0.3)
    t0 = time.monotonic()
    with open(files["client.out"], "w") as co, open(files["client.err"], "w") as ce:
        cli = subprocess.Popen(ccmd, stdout=co, stderr=ce)
    if attach:
        attach("sender", cli.pid)
    # wait4 reaps a child and returns its resource usage; the Popen objects are only used for their pids from here on
    cli_ru, cli_status = None, None
    deadline = time.monotonic() + duration_s + 60
    while time.monotonic() < deadline:
        pid, status, ru = os.wait4(cli.pid, os.WNOHANG)
        if pid:
            cli_ru, cli_status = ru, status
            break
        time.sleep(0.02)
    if cli_ru is None:
        os.kill(cli.pid, 9)
        os.kill(srv.pid, 9)
        os.wait4(cli.pid, 0)
        os.wait4(srv.pid, 0)
        raise RuntimeError("the iperf client did not finish")
    wall = time.monotonic() - t0
    # the server prints its line when the client has ended; wait for it, then stop it
    deadline = time.monotonic() + 10
    while time.monotonic() < deadline and not summary_line(parse_csv(read_file(files["server.out"]))):
        time.sleep(0.05)
    os.kill(srv.pid, 15)
    _, _, srv_ru = os.wait4(srv.pid, 0)
    cout, sout = read_file(files["client.out"]), read_file(files["server.out"])
    cl, sv = summary_line(parse_csv(cout)), summary_line(parse_csv(sout))
    if cli_status != 0 or cl is None:
        raise RuntimeError("the iperf client failed (status %s): %s %s" % (cli_status, cout.strip()[-200:], read_file(files["client.err"]).strip()[-200:]))
    if sv is None:
        raise RuntimeError("the iperf server printed no report: %r" % sout[-200:])
    shutil.rmtree(work, ignore_errors=True)
    return {"version": version, "path": path, "server_cmd": scmd, "client_cmd": ccmd, "client": cl, "server": sv, "wall_s": wall,
            "server_rusage": srv_ru, "client_rusage": cli_ru, "proto": proto, "size": size, "port": port, "pids": (srv.pid, cli.pid)}


def zero_summary():
    with open(PEER_SCHEMA) as f:
        return schema_defaults.empty(json.load(f))


def zero_stats():
    with open(STATS_SCHEMA) as f:
        return schema_defaults.empty(json.load(f))


def zero_evidence():
    with open(VERDICT_SCHEMA) as f:
        schema = json.load(f)
    return schema_defaults.empty(schema["properties"]["evidence"], schema)


def evaluate(evidence, peer_bin):
    """The verdict document of `evidence`: mdp_peer --evaluate is the one place the rules are written."""
    doc = json.load(open(VERDICT_SCHEMA))
    doc = schema_defaults.empty(doc)
    doc["evidence"] = evidence
    with tempfile.NamedTemporaryFile("w", suffix=".json", delete=False) as f:
        json.dump(doc, f)
        path = f.name
    try:
        p = subprocess.run([peer_bin, "--evaluate", path], capture_output=True, text=True)
    finally:
        os.unlink(path)
    if p.returncode not in (0, 1):
        raise RuntimeError("mdp_peer --evaluate failed (%d): %s" % (p.returncode, p.stderr.strip()))
    return json.loads(p.stdout)


def peer_files(run, role, out_prefix, peer_bin, args):
    """Writes OUT_PREFIX.json, .csv and .verdicts.json of one side ("sender": the client, "receiver": the server) in the formats
    of mdp_peer. `args` carries what the run was asked for (profile, count, duration, rate)."""
    line = run["client"] if role == "sender" else run["server"]
    size, udp = run["size"], run["proto"] == "udp"
    s = zero_summary()
    st = zero_stats()
    nbytes = line["bytes"]
    # iperf prints the interval with one decimal; its own rate and the bytes give the time more exactly
    seconds = nbytes * 8 / line["bits_per_s"] if line["bits_per_s"] > 0 else max(line["end_s"] - line["start_s"], 1e-9)
    if not udp:
        msgs = nbytes // size
    elif role == "sender":
        msgs = run["server"].get("total", 0)  # the datagrams iperf's server counted: received and lost
    else:
        msgs = run["server"].get("total", 0) - run["server"].get("lost", 0)
    bulk = args.get("profile") == "bulk"
    s.update({
        "tool": "iperf2", "profile": args.get("profile", "iops"), "pattern": "uni", "role": role,
        "listen": "%s:%d" % (LOCAL, run["port"] if role == "receiver" else run["client"]["sport"]),
        "destinations": ("%s:%d@1" % (LOCAL, run["port"])) if role == "sender" else "",
        "size_spec": str(size), "rate_spec": "max" if not udp else "%gbps" % args.get("rate_bps", 0),
        "mode": "closed_loop" if role == "sender" else "receive_only", "verify": False, "checksum": "off",
        "library_config": "transport=%s;%s;len=%d;window=%s" % (run["proto"], run["version"].replace(" ", "_"), size, args.get("window") or "default"),
        "requested_duration_s": float(args.get("duration_s", 0)) if not args.get("count") else 0.0,
        "requested_count": int(args.get("count", 0)),
        "generation_s": seconds, "run_s": run["wall_s"], "window_s": seconds, "window_basis": "duration" if not args.get("count") else "count",
        "tx_messages": msgs if role == "sender" else 0, "tx_payload_bytes": nbytes if role == "sender" else 0,
        "msgs_per_s": nbytes / size / seconds, "payload_gbytes_per_s": nbytes / seconds / 1e9,
        "payload_gbit_per_s": nbytes * 8 / seconds / 1e9,
        "rate_source": "wire_report", "primary_metric": "payload_gbytes_per_s" if bulk else "messages_per_s",
        "primary_label": "wire rate", "drain_completed": True,
    })
    s["primary_value"] = s["payload_gbytes_per_s"] if bulk else s["msgs_per_s"]
    s["primary_unit"] = "GB/s" if bulk else "msg/s"
    s["verification_clean"] = False
    ru = run.get("server_rusage") if role == "receiver" else run.get("client_rusage")
    if ru is not None:
        s["cpu_user_s"], s["cpu_system_s"] = ru.ru_utime, ru.ru_stime
        handled = max(1, nbytes // size)
        s["cpu_ns_per_msg"] = (ru.ru_utime + ru.ru_stime) * 1e9 / handled
        s["cpu_ns_per_byte"] = (ru.ru_utime + ru.ru_stime) * 1e9 / max(1, nbytes)
    c = st["counters"]
    packets = msgs
    if role == "sender":
        c["tx_packets"] = c["tx_data_packets"] = c["messages_sent"] = c["tx_decided_packets"] = packets
        c["tx_bytes"] = c["tx_data_bytes"] = c["tx_decided_bytes"] = nbytes
    else:
        c["rx_packets"] = c["rx_data_packets"] = c["messages_received"] = packets
        c["rx_bytes"] = c["rx_data_bytes"] = nbytes
    ev = zero_evidence()
    ev.update({"role": role, "verify": False, "receives_load": role == "receiver", "completion_defined": True,
               "expected_sources_met": True, "drain_completed": True, "library_quiet": True,
               "clock_step_limit_ns": 50_000_000, "rss_available": False})
    verdicts = evaluate(ev, peer_bin)
    s["failure"] = "; ".join(v["detail"] for v in verdicts["verdicts"].values() if v["status"] == "fail")
    s["exit_status"] = 1 if verdicts["failed"] else 0
    s["stats"] = st
    # the series: the counters at the start (zero) and at the end
    with open(STATS_SCHEMA) as f:
        cols = json.load(f)["x-csv-columns"]
    rows = []
    for t_ms, counters in ((0, {}), (int(seconds * 1000), c)):
        row = {"schema": st["schema"], "t_ms": t_ms, "scope": "instance"}
        row.update(counters)
        rows.append(["" if k in ("peer", "address", "ccmid", "pccmid", "path_mtu", "mtu_refused") else str(row.get(k, 0)) for k in cols])
    with open(out_prefix + ".csv", "w", newline="") as f:
        w = csv.writer(f)
        w.writerow(cols)
        w.writerows(rows)
    with open(out_prefix + ".json", "w") as f:
        json.dump(s, f, indent=1)
        f.write("\n")
    with open(out_prefix + ".verdicts.json", "w") as f:
        json.dump(verdicts, f, indent=1)
        f.write("\n")
    return s, verdicts


def main():
    if len(sys.argv) == 2 and sys.argv[1] == "--version":
        try:
            print(find()[1])
            return 0
        except Unavailable as e:
            print("unavailable (%s)" % e)
            return 3
    if len(sys.argv) < 2 or sys.argv[1] not in ("tcp", "udp"):
        print(__doc__)
        return 2
    import baseline
    return baseline.main(["iperf_" + sys.argv[1]] + sys.argv[2:])


if __name__ == "__main__":
    sys.exit(main())
