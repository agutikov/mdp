"""Every key of a collectors document, with its unit and meaning (the names the metric pages cite).

A test walks real documents and fails on a key that is not listed here; tools/gen_metrics_index.py accepts these names in
the pages of docs/metrics. Maps with run-dependent keys (`cpu_by_thread_name_s`, the `threads` map of a series row) are not listed key by key.
"""
FIELDS = {
    # every figure
    "available": ("boolean", "the figure was collected; false: it was not, and `reason` says why (never a zero)"),
    "reason": ("text", "why a figure is unavailable"),
    "owner_command": ("text", "the command the owner may run to make it available; the collectors never run it"),
    "collectors_version": ("integer", "version of the document layout"),
    "label": ("text", "what the numbers are worth on this host: `orientation only: ...` unless on mains power in the performance profile"),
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
    "running_percent": ("percent", "share of the time the counter was on the PMU (below 100: multiplexed)"),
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
