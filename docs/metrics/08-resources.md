# Resources

CPU, memory and queues the run uses: per-thread CPU, resident memory, allocations and the sizes of the library's queues.

CPU times of the peer's process come from `getrusage`; per-thread times from `/proc/self/task/*/stat` at clock tick resolution (10 ms). The threads are named `mdp-send`, `mdp-recv` (the library's) and `peer-gen`, `peer-rx`, `peer-evt` (the peer's own).

The collectors (`tools/collect`, see [conventions](00-conventions.md)) attach to a running process from outside and read `/proc/<pid>` every `interval_s` (50 ms by default): CPU, resident memory, context switches and faults of every thread, as a series and as totals. The totals are those of the last sample, which trails the exit of the process by up to one interval; a thread that exits between two samples keeps the last value seen. A source that cannot be read gives `available: false` and a reason, never a 0.

### `cpu_utilization_process`

CPU seconds the process used over the run, as a share of one core: $(U + S) / T_\text{run}$ with $U$ user and $S$ system time. A process with several busy threads exceeds 1.

- **Unit:** cores (CPU seconds per second)
- **Measured:** peer
- **Names:** `cpu_user_s`, `cpu_system_s`, `run_s`
- **Status:** available
- **Cost:** one `getrusage` call at the end of the run
- **Check:** `cpu_threads_le_process`

### `cpu_utilization_thread`

CPU seconds of each thread over the run as a share of one core: $c_\text{thread} / T_\text{run}$. A thread cannot use more than the run, and the threads together no more than the process. The peer reports the library's threads and its own together over the run; the collectors list every thread by name with its `cpu_s` and `cpu_share` and keep the series (`series`: the CPU of every thread at every sample, so the utilisation of an interval is a difference of two rows over the time between them).

- **Unit:** cores (CPU seconds per second)
- **Measured:** peer (summary, over the run); external (`/proc/<pid>/task/*/stat`, per thread and over time)
- **Names:** `cpu_recv_thread_s`, `cpu_send_thread_s`, `cpu_app_threads_s`, `cpu_threads_known`, `run_s`, `threads`, `cpu_share`, `observed_s`, `series`, `cpu_by_thread_name_s`
- **Status:** available
- **Cost:** one read of `/proc` per thread per sample (50 ms)
- **Check:** `cpu_threads_le_process`, `thread_cpu_series_consistent`

### `rss`

Resident memory of the process, current and peak.

- **Unit:** bytes
- **Measured:** external (`/proc/<pid>/status`: `VmRSS` and `VmHWM`)
- **Names:** `rss_bytes`, `rss_peak_bytes`
- **Status:** available
- **Cost:** one read of `/proc` per sample
- **Check:** `rss_consistent`

### `allocations`

Memory allocations and allocated bytes per message in the data path. The count is that of `operator new` in the whole process, the library's and `mdp_peer`'s together, over its life (start-up and shutdown included); two runs of different length give the figure of the data path alone (`tools/collect/allocs.py`, `marginal`). Without the counter the figure is unavailable.

- **Unit:** allocations per message; bytes per message
- **Measured:** external (a counting `operator new` preloaded into `mdp_peer`: a `-Dcount_allocs=true` test build, `libmdp_count_allocs.so`)
- **Names:** `allocations`, `allocated_bytes`, `deallocations`, `allocations_per_message`, `allocated_bytes_per_message`
- **Status:** available
- **Cost:** a test build only; the library and release builds are untouched
- **Check:** `allocations_per_message_consistent`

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
