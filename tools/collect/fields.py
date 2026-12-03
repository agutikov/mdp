"""Every key of a collectors document, of a fingerprint and of the benchmark section, with its unit and meaning (the names the metric pages cite),
and the layout of both documents.

FIELDS (collectors) and FINGERPRINT_FIELDS give each key its unit and meaning; COLLECTORS and FINGERPRINT give the shape.
tools/gen_run_schema.py turns the layouts into the schema of docs/run-schema.json and the tables of docs/run-record.md, so
a key missing from a table, or a layout that names an unlisted key, fails its `--check`. A test walks real documents and
fails on a key that is not listed here; tools/gen_metrics_index.py accepts these names in the pages of docs/metrics. Maps
with run-dependent keys (`cpu_by_thread_name_s`, the `threads` map of a series row) are not listed key by key.

The layout language (a type is one of):
  "u" "d" "s" "b" "x"   unsigned integer, number, string, boolean, any value
  a type with "?"       the value, or an unavailable figure in its place (`{"available": false, "reason": ...}`)
  "!"                   an unavailable figure (only)
  ("or", T, T ...)      one of the types; "null" is the JSON null
  ("const", V)          that value
  ("fig", {..})         a figure: an object with `available` true and the fields given, or an unavailable figure
  {"key": T, "key?": T} an object with exactly these keys; a key marked "?" may be absent
  {"*": T}              an object with any keys, every value of type T
  [T]                   a list of T
"""
FIELDS = {
    # every figure
    "available": ("boolean", "the figure was collected; false: it was not, and `reason` says why (never a zero)"),
    "reason": ("text", "why a figure is unavailable"),
    "owner_command": ("text", "the command the owner may run to make it available; the collectors never run it"),
    "collectors_version": ("integer", "version of the document layout"),
    # process
    "process": ("section", "CPU, memory, context switches and faults of the process, sampled from /proc/<pid>"),
    "pid": ("integer", "process id"),
    "interval_s": ("seconds", "sampling interval"),
    "samples": ("integer", "samples taken"),
    "observed_s": ("seconds", "time from attaching to the last sample"),
    "cpu_user_s": ("seconds", "user CPU time of the process at the last sample"),
    "cpu_system_s": ("seconds", "system CPU time of the process at the last sample"),
    "cpu_s": ("seconds", "CPU time (user plus system) at the last sample"),
    "cpu_share": ("cores", "cpu_s over observed_s: CPU seconds per second (a thread above 1 is impossible)"),
    "threads": ("list", "every thread seen: name, tid, CPU, context switches, faults, first and last sample"),
    "tid": ("integer", "thread id"),
    "name": ("text", "thread name (mdp-send, mdp-recv, peer-gen, peer-rx, peer-evt)"),
    "user_s": ("seconds", "user CPU time of the thread"),
    "system_s": ("seconds", "system CPU time of the thread"),
    "first_seen_s": ("seconds", "time of the first sample that saw the thread"),
    "last_seen_s": ("seconds", "time of the last sample that saw the thread"),
    "cpu_by_thread_name_s": ("seconds", "CPU of the threads summed by thread name"),
    "voluntary_ctxt_switches": ("switches", "the thread (or all threads) gave up the CPU"),
    "involuntary_ctxt_switches": ("switches", "the thread (or all threads) was preempted"),
    "minor_faults": ("faults", "page faults served without I/O"),
    "major_faults": ("faults", "page faults that needed I/O"),
    "rss_bytes": ("bytes", "resident set size at the last sample"),
    "rss_peak_bytes": ("bytes", "highest resident set size (VmHWM) seen"),
    "rss": ("section", "unavailable: the process has no memory lines in /proc/<pid>/status"),
    "series": ("list", "one row per sample: t_s, process cpu_s, rss_bytes and cpu_s of every thread by tid"),
    "t_s": ("seconds", "time of the sample from attaching"),
    # sockets
    "sockets": ("section or count", "the UDP sockets of the process (queue peaks and drops) or their number in ss"),
    "local_port": ("port", "local port of the socket"),
    "rx_queue_peak": ("bytes", "highest receive queue seen in /proc/net/udp"),
    "tx_queue_peak": ("bytes", "highest send queue seen in /proc/net/udp"),
    "drops": ("datagrams", "datagrams the kernel dropped at the socket (/proc/net/udp drops column), summed over the sockets"),
    "ss": ("section", "queues from `ss -uamn`"),
    "recv_q_peak": ("bytes", "highest Recv-Q seen by ss"),
    "send_q_peak": ("bytes", "highest Send-Q seen by ss"),
    # host counters over the run
    "kernel": ("section", "the change of the host's counters over the run (whole network namespace)"),
    "udp": ("section", "UDP counters of /proc/net/snmp (what nstat prints as Udp...)"),
    "ip": ("section", "IP fragmentation and reassembly counters"),
    "softirq": ("section", "softirq counts over the run"),
    "in_datagrams": ("datagrams", "UdpInDatagrams"),
    "no_ports": ("datagrams", "UdpNoPorts"),
    "in_errors": ("datagrams", "UdpInErrors"),
    "out_datagrams": ("datagrams", "UdpOutDatagrams"),
    "rcvbuf_errors": ("datagrams", "UdpRcvbufErrors"),
    "sndbuf_errors": ("datagrams", "UdpSndbufErrors"),
    "in_csum_errors": ("datagrams", "UdpInCsumErrors"),
    "mem_errors": ("datagrams", "UdpMemErrors"),
    "frag_oks": ("datagrams", "IpFragOKs"),
    "frag_fails": ("datagrams", "IpFragFails"),
    "frag_creates": ("fragments", "IpFragCreates"),
    "reasm_timeout": ("datagrams", "IpReasmTimeout"),
    "reasm_reqds": ("fragments", "IpReasmReqds"),
    "reasm_oks": ("datagrams", "IpReasmOKs"),
    "reasm_fails": ("datagrams", "IpReasmFails"),
    "net_rx": ("softirqs", "NET_RX softirqs of all CPUs"),
    "net_tx": ("softirqs", "NET_TX softirqs of all CPUs"),
    "total": ("softirqs", "softirqs of every kind"),
    "net_rx_share": ("ratio", "net_rx over total"),
    "net_tx_share": ("ratio", "net_tx over total"),
    # hardware counters
    "perf": ("section", "cycles, instructions and cache misses of the process from perf stat"),
    "scope": ("text", "user (counted at user level) or user+kernel"),
    "basis": ("text", "what the figure is taken over"),
    "note": ("text", "a caveat of the figure"),
    "perf_event_paranoid": ("integer", "kernel.perf_event_paranoid of the host"),
    "cycles": ("cycles", "processor cycles of the process from attach to exit"),
    "instructions": ("instructions", "retired instructions of the process from attach to exit"),
    "cache_misses": ("misses", "cache misses of the process from attach to exit"),
    "value": ("count", "the counter, summed over core types"),
    "running_percent": ("percent", "share of the process's time the counter was counting; the smallest over the core types. A CPU with two core types lists each event once per type, each line with the share of the time the process ran on that type (`perf stat -x, -e cycles:u -- COMMAND`, field 5 of each line; the shares of the types add up to about 100), so a value below 100 there is the share on the less used type, not multiplexing; on a CPU with one core type it is multiplexing"),
    # allocations
    "allocations": ("section or count", "operator new calls of the process (count_allocs build, preloaded counter)"),
    "allocated_bytes": ("bytes", "bytes requested by those calls"),
    "deallocations": ("count", "operator delete calls"),
    "allocations_per_message": ("allocations", "allocations over messages"),
    "allocated_bytes_per_message": ("bytes", "allocated bytes over messages"),
    "messages": ("messages", "messages the figure is divided by"),
    # stability
    "stability": ("section", "variance of the rate and stalls, from the CSV time series"),
    "intervals": ("integer", "sampling intervals of the series"),
    "tx_packets_cv": ("ratio", "coefficient of variation of the datagrams sent per interval"),
    "rx_packets_cv": ("ratio", "coefficient of variation of the datagrams received per interval"),
    "messages_delivered_cv": ("ratio", "coefficient of variation of the messages delivered per interval"),
    "stall_intervals": ("intervals", "intervals with no datagram sent or received while transmissions were pending"),
    "longest_stall_ms": ("milliseconds", "the longest run of consecutive stalled intervals"),
    # derived
    "derived": ("section", "figures computed from the above and the peer's summary"),
    "payload_bytes": ("bytes", "payload bytes sent plus received (the peer's own definition)"),
    "messages_per_cpu_s": ("messages per CPU second", "messages per second per core used: the inverse of CPU per message"),
    "cpu_window_basis": ("text", "how the peer's window ends"),
    "sendmmsg_datagrams_per_call": ("datagrams", "mean datagrams per sendmmsg call"),
    "recvmmsg_datagrams_per_call": ("datagrams", "mean datagrams per recvmmsg call"),
    "counter_scope": ("text", "user or user+kernel: what the hardware counters count"),
    "cycles_per_message": ("cycles", "cycles over messages sent plus received"),
    "cycles_per_payload_byte": ("cycles", "cycles over payload bytes sent plus received"),
    "instructions_per_message": ("instructions", "instructions over messages sent plus received"),
    "instructions_per_cycle": ("ratio", "instructions over cycles"),
}

# The fingerprint (tools/collect/fingerprint.py). `available` and `reason` are those of FIELDS.
FINGERPRINT_FIELDS = {
    "fingerprint_version": ("integer", "version of the document layout"),
    "kernel": ("section", "the running kernel"),
    "release": ("text", "kernel release (uname -r)"),
    "version": ("text", "kernel version string"),
    "machine": ("text", "machine architecture"),
    "cpu": ("section", "processor model and frequency settings"),
    "model": ("text", "processor model name"),
    "logical_cpus": ("cpus", "logical processors"),
    "smt_active": ("boolean", "simultaneous multithreading is on"),
    "hybrid_core_types": ("text per core type", "the processors of each core type of a hybrid processor, as a range; `none` for a processor with one type"),
    "governor": ("processors per governor", "how many processors use each cpufreq governor"),
    "scaling_driver": ("text", "cpufreq driver of the first processor"),
    "turbo_enabled": ("boolean", "turbo (boost) frequencies are allowed"),
    "memory_total_bytes": ("bytes", "installed memory (MemTotal)"),
    "power": ("section", "power source and platform profile"),
    "ac_online": ("boolean", "the mains adapter is connected"),
    "platform_profile": ("text", "ACPI platform profile (performance, balanced, low-power ...)"),
    "sysctl": ("section", "kernel settings that matter to UDP and to perf"),
    "perf_event_paranoid": ("integer", "kernel.perf_event_paranoid"),
    "rmem_max": ("bytes", "net.core.rmem_max: the largest receive buffer a socket may ask for"),
    "wmem_max": ("bytes", "net.core.wmem_max: the largest send buffer a socket may ask for"),
    "rmem_default": ("bytes", "net.core.rmem_default"),
    "wmem_default": ("bytes", "net.core.wmem_default"),
    "netdev_max_backlog": ("datagrams", "net.core.netdev_max_backlog: the input queue of a processor"),
    "interfaces": ("section", "one entry per interface the run used, by name"),
    "mtu": ("bytes", "interface MTU"),
    "tx_queue_len": ("datagrams", "transmit queue length of the interface"),
    "qdisc": ("text", "queueing discipline of the interface"),
    "offloads": ("text per flag", "state (on, off) of the offload flags that change what the kernel does per datagram"),
    "driver": ("text", "network driver"),
    "build": ("section", "how the library and mdp_peer were built"),
    "directory": ("text", "build directory (the user's home and the repository are shortened)"),
    "options": ("section", "meson options that change the code (build type, optimisation, sanitizers, tracing, allocation counting)"),
    "library_compile": ("section", "compiler and flags of the library's main source file"),
    "compiler": ("text", "compiler command"),
    "flags": ("text", "compiler flags that change the code"),
    "compiler_version": ("text", "first line of the compiler's --version"),
    "git": ("section", "source revision"),
    "commit": ("text", "git commit of the tree"),
    "dirty": ("boolean", "tracked files differ from the commit"),
    "tools": ("section", "versions of the external programs the run used, by program name (iperf), as the program reports them; absent when it used none"),
    "python": ("text", "version of the python that recorded the run"),
    "label": ("text", "what the numbers are worth on this host: `orientation only: ...` unless on mains power in the performance profile"),
}

# The `bench` section of a run record (tools/bench/run.py): what the benchmark runner knew about the run besides what it
# measured. Absent from a run taken by hand (tools/collect/run_collected.py, tools/bench/baseline.py).
BENCH_FIELDS = {
    "run_id": ("text", "name of the run's folder: the variant, the varied value and the repeat, and a hash of the sweep, variant, value, repeat, commit (with a hash of the uncommitted changes of a dirty tree), the quick override and the tag"),
    "sweep": ("text", "name of the sweep file"),
    "class": ("text", "class of the sweep: reqresp, iops or bulk"),
    "variant": ("text", "the program under measurement: unoptimized, optimized, original, tcp_framed, udp_mmsg, udp_raw, iperf_tcp or iperf_udp"),
    "parameter": ("text", "the one parameter the sweep varies"),
    "value": ("value", "its value at this run"),
    "repeat": ("number", "repeat number of this run within the sweep, from 1"),
    "seed": ("number", "seed given to the peers: the repeat number"),
    "labels": ("text", "what every result of this run is labelled with (the sweep's labels, the variant's, the environment's)"),
    "duration_s": ("seconds", "duration the peers were asked to generate for, the quick override applied"),
    "warmup_s": ("seconds", "warm-up the peers leave out of their rates, the quick override applied"),
    "quick": ("section", "null, or the short form the sweep was run in (`--quick`): the duration, warm-up and repeats it was shortened to; such a run is never a result"),
    "repeats": ("number", "repeats of the sweep after the override"),
    "cpu_budget": ("cpus", "the CPUs the processes of the run share: the same for every variant of a point"),
    "cpus": ("text", "the CPU list every process was pinned to with taskset"),
    "placement": ("text per process", "the `Cpus_allowed_list` of each process read from /proc after it started"),
    "orientation_only": ("boolean", "the host was not on mains power in the performance profile with the performance governor: the numbers are orientation only"),
    "orientation_reasons": ("text", "why the run is orientation only (empty when it is not)"),
    "flags": ("section", "everything that makes the run less than a result: verdict failed, collector missing, power state, dirty tree, build type, environment, noisy neighbour, placement"),
    "flag": ("text", "name of the flag"),
    "category": ("text", "the eligibility class the flag belongs to: verdicts, collectors, governor, environment or clean_tree"),
    "detail": ("text", "what was seen"),
    "eligible": ("boolean", "no flag of a class the sweep requires (its `eligibility.require`) is set"),
    "environment_checks": ("section", "the `check` commands of tools/env that held before the run started (a run whose check did not hold is refused)"),
    "command": ("text", "the check command as it was run"),
    "status": ("text", "held, differs or unavailable"),
    "exit_code": ("status", "exit status of the check"),
    "load_average": ("load", "the 1, 5 and 15 minute load averages when the run started (information; the noisy-neighbour flag rests on the busy share of the run's CPUs)"),
    "busy_share_of_cpus": ("ratio", "share of the run's CPUs that other work used in the half second before the run started"),
    "reference_messages_per_s": ("messages per second", "the closed-loop maximum of the same point and variant that an offered load is a percentage of"),
    "drivers": ("text", "what the run's drivers did: a restart, an outage"),
}

BENCH = {
    "run_id": "s", "sweep": "s", "class": "s", "variant": "s", "parameter": "s", "value": "x", "repeat": "u", "seed": "u",
    "labels": ["s"], "duration_s": "d", "warmup_s": "d",
    "quick": ("or", "null", {"duration_s": "d", "warmup_s": "d", "repeats": "u"}),
    "cpu_budget": "u", "cpus": "s", "placement": {"*": "s"},
    "orientation_only": "b", "orientation_reasons": ["s"],
    "flags": [{"flag": "s", "category": "s", "detail": "s"}], "eligible": "b",
    "environment_checks": [{"command": "s", "status": "s", "exit_code": "u"}],
    "load_average": ["d"], "busy_share_of_cpus": "d?",
    "reference_messages_per_s?": "d",
    "drivers": ["s"],
}

_SOCKET = {"local_port": "u", "rx_queue_peak": "u", "tx_queue_peak": "u", "drops": "u"}

# The collectors document (tools/collect/collect.py), the `collectors` of a peer of a run record.
COLLECTORS = {
    "collectors_version": "u",
    "process": ("fig", {
        "pid": "u", "interval_s": "d", "samples": "u", "observed_s": "d", "cpu_user_s": "d", "cpu_system_s": "d", "cpu_s": "d",
        "threads": [{"tid": "u", "name": "s", "cpu_s": "d", "user_s": "d", "system_s": "d", "voluntary_ctxt_switches": "u",
                     "involuntary_ctxt_switches": "u", "minor_faults": "u", "major_faults": "u", "first_seen_s": "d",
                     "last_seen_s": "d", "cpu_share?": "d"}],
        "cpu_by_thread_name_s": {"*": "d"},
        "voluntary_ctxt_switches": "u", "involuntary_ctxt_switches": "u", "minor_faults": "u", "major_faults": "u",
        "series": [{"t_s": "d", "cpu_s": "d", "rss_bytes": ("or", "u", "null"), "threads": {"*": "d"}}],
        "cpu_share?": "d", "rss_bytes?": "u", "rss_peak_bytes?": "u", "rss?": "!",
    }),
    "sockets": ("fig", {"sockets": [_SOCKET], "drops": "u",
                        "ss": ("fig", {"recv_q_peak": "u", "send_q_peak": "u", "sockets": "u"})}),
    "kernel": {
        "udp": ("fig", {"in_datagrams": "u?", "no_ports": "u?", "in_errors": "u?", "out_datagrams": "u?", "rcvbuf_errors": "u?",
                        "sndbuf_errors": "u?", "in_csum_errors": "u?", "mem_errors": "u?"}),
        "ip": ("fig", {"frag_oks": "u?", "frag_fails": "u?", "frag_creates": "u?", "reasm_timeout": "u?", "reasm_reqds": "u?",
                       "reasm_oks": "u?", "reasm_fails": "u?"}),
        "softirq": ("fig", {"net_rx": "u", "net_tx": "u", "total": "u", "net_rx_share": "d?", "net_tx_share?": "d"}),
    },
    "perf": ("fig", {
        "scope": "s", "basis": "s", "note?": "s", "owner_command?": "s",
        "cycles": ("fig", {"value": "u", "running_percent": "d"}),
        "instructions": ("fig", {"value": "u", "running_percent": "d"}),
        "cache_misses": ("fig", {"value": "u", "running_percent": "d"}),
    }),
    "allocations": ("fig", {"allocations": "u", "allocated_bytes": "u", "deallocations": "u", "allocations_per_message?": "d",
                            "allocated_bytes_per_message?": "d", "messages?": "u", "basis?": "s"}),
    "stability": ("fig", {"intervals": "u", "tx_packets_cv": "d?", "rx_packets_cv": "d?", "messages_delivered_cv": "d?",
                          "stall_intervals": "u", "longest_stall_ms": "d"}),
    "derived": ("fig", {
        "messages": "u", "payload_bytes": "u", "messages_per_cpu_s": "d?", "cpu_window_basis?": "s",
        "sendmmsg_datagrams_per_call": "d?", "recvmmsg_datagrams_per_call": "d?", "counter_scope?": "s",
        "cycles_per_message": "d?", "cycles_per_payload_byte": "d?", "instructions_per_message": "d?", "instructions_per_cycle": "d?",
    }),
}
# What an unavailable figure may carry besides its reason.
UNAVAILABLE_EXTRA = {"owner_command": "s", "perf_event_paranoid": "u"}

# The fingerprint (tools/collect/fingerprint.py), the `fingerprint` of a run record.
FINGERPRINT = {
    "fingerprint_version": "u",
    "kernel": {"release": "s", "version": "s", "machine": "s"},
    "cpu": ("fig", {"model": "s?", "logical_cpus": "u", "smt_active": "b?", "hybrid_core_types": ("or", {"*": "s"}, ("const", "none")),
                    "governor": ("or", {"*": "u"}, "!"), "scaling_driver": "s?", "turbo_enabled": "b?", "memory_total_bytes": "u?"}),
    "power": ("fig", {"ac_online": "b?", "platform_profile": "s?"}),
    "sysctl": ("fig", {"perf_event_paranoid": "u?", "rmem_max": "u?", "wmem_max": "u?", "rmem_default": "u?", "wmem_default": "u?",
                       "netdev_max_backlog": "u?"}),
    "interfaces": {"*": ("fig", {"mtu": "u?", "tx_queue_len": "u?", "qdisc": "s?", "offloads": ("or", {"*": "s"}, "!"), "driver": "s?"})},
    "build": ("fig", {"directory": "s", "options": {"*": "x"},
                      "library_compile": ("or", "!", {"compiler": "s", "flags": ["s"], "compiler_version": "s?"})}),
    "git": ("fig", {"commit": "s", "dirty": "b?"}),
    "tools?": {"*": "s"},
    "python": "s",
    "label": "s",
}


def layout_keys(layout, out=None):
    """Every fixed key a layout names (map keys and the optional mark left out)."""
    out = set() if out is None else out
    if isinstance(layout, dict):
        for k, v in layout.items():
            if k != "*":
                out.add(k.rstrip("?"))
            layout_keys(v, out)
    elif isinstance(layout, (list, tuple)):
        for v in layout:
            layout_keys(v, out)
    return out


def unregistered(doc):
    """Keys of a collectors document that are not in FIELDS."""
    missing = set()

    def walk(x, dynamic=False):
        if isinstance(x, dict):
            for k, v in x.items():
                if not dynamic and k not in FIELDS:
                    missing.add(k)
                walk(v, dynamic or k == "cpu_by_thread_name_s" or (k == "threads" and isinstance(v, dict)))
        elif isinstance(x, list):
            for v in x:
                walk(v, dynamic)

    walk(doc)
    return missing
