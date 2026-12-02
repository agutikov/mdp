# Resources

CPU, memory and queues the run uses: per-thread CPU, resident memory, allocations and the sizes of the library's queues.

CPU times of the peer's process come from `getrusage`; per-thread times from `/proc/self/task/*/stat` at clock tick resolution (10 ms). The threads are named `mdp-send`, `mdp-recv` (the library's) and `peer-gen`, `peer-rx`, `peer-evt` (the peer's own).

### `cpu_utilization_process`

CPU seconds the process used over the run, as a share of one core: $(U + S) / T_\text{run}$ with $U$ user and $S$ system time. A process with several busy threads exceeds 1.

- **Unit:** cores (CPU seconds per second)
- **Measured:** peer
- **Names:** `cpu_user_s`, `cpu_system_s`, `run_s`
- **Status:** available
- **Cost:** one `getrusage` call at the end of the run
- **Check:** `cpu_threads_le_process`

### `cpu_utilization_thread`

CPU seconds of each thread over the run as a share of one core: $c_\text{thread} / T_\text{run}$. A thread cannot use more than the run, and the threads together no more than the process. Over the run only; a figure per sampling interval is not exported.

- **Unit:** cores (CPU seconds per second)
- **Measured:** peer (library receiver and sender threads, the peer's own threads together)
- **Names:** `cpu_recv_thread_s`, `cpu_send_thread_s`, `cpu_app_threads_s`, `cpu_threads_known`, `run_s`
- **Status:** partly
- **Missing:** a time series per thread (utilisation per interval), and the peer's own threads one by one
- **Cost:** one read of `/proc` per thread at the end of the run
- **Check:** `cpu_threads_le_process`

### `rss`

Resident memory of the process, current and peak.

- **Unit:** bytes
- **Measured:** external (`/proc/<pid>/status`)
- **Names:** none
- **Status:** not available
- **Missing:** a collector of the resident set size
- **Cost:** one read of `/proc` per sample
- **Check:** `predicate_unavailable_is_not_zero`

### `allocations`

Memory allocations and allocated bytes per message in the data path.

- **Unit:** allocations per message; bytes per message
- **Measured:** external (a counting allocator in a test build)
- **Names:** none
- **Status:** not available
- **Missing:** an allocation counter
- **Cost:** a test build only; release builds are untouched
- **Check:** `predicate_unavailable_is_not_zero`

### `reassembly_memory`

Memory held by messages being reassembled (their sizes and bitmaps): the gauge `reassembly_bytes`, which never exceeds `max_reassembly_bytes`, and its highest value in the peer's samples (every 20 ms), `reassembly_bytes_peak`.

- **Unit:** bytes
- **Measured:** library (gauge); peer (peak)
- **Names:** `reassembly_bytes`, `reassembly_bytes_peak`, `max_reassembly_bytes`
- **Status:** available
- **Cost:** the gauge is mirrored by the thread that changes it; the peer samples it
- **Check:** `reassembly_within_limit`, `drained_gauges_zero`

### `queue_peak`

Highest value of each queue gauge (`pending_transmissions`, `incomplete_messages`, `delivery_queue_length`) during the run. The gauges are in every row of the time series; a peak field is not exported.

- **Unit:** messages
- **Measured:** library (gauges, from the time series)
- **Names:** `pending_transmissions`, `incomplete_messages`, `delivery_queue_length`
- **Status:** partly
- **Missing:** a peak per gauge in the summary; the series gives the highest sampled value, not the highest value
- **Cost:** none beyond the counters the library keeps
- **Check:** `gauges_sum_over_peers`
