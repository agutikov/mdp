# Tail latency

The percentiles of each latency kind: p50, p90, p95, p99, p99.9 and the maximum, and how far the estimate can be from the true percentile.

A percentile is taken from a log-linear histogram of the samples (8 sub-buckets per power of two, in nanoseconds). The estimate of the $q$-quantile of $n$ samples is the upper bound of the bucket that holds the sample of rank $\lfloor qn \rfloor$ in sorted order, capped by the maximum:

$$ x_{(\lfloor qn \rfloor)} \;\le\; \hat{x}_q \;<\; \tfrac{9}{8}\, x_{(\lfloor qn \rfloor)} \qquad (x_{(\lfloor qn \rfloor)} \ge 8 \text{ ns}) $$

below 8 ns it is exact. The estimate never undershoots and overshoots by less than 12.5 %; percentiles do not decrease with $q$; the maximum is exact. A tail percentile needs enough samples: p99.9 of 1000 samples or fewer is the maximum.

### `percentile_estimate`

The estimate defined above, for any of the kinds. The bound is held against an exact sorted reference on seeded uniform, two-cluster and heavy-tailed data.

- **Unit:** nanoseconds (the summary shows microseconds)
- **Measured:** library (`mdp/histogram.h`) and peer
- **Names:** none
- **Status:** available
- **Cost:** one histogram insertion per sample, fixed memory
- **Check:** `percentile_reference`

### `tail_rtt`

Percentiles of the round trip time.

- **Unit:** microseconds
- **Measured:** peer (requester)
- **Names:** `rtt_us_p50`, `rtt_us_p90`, `rtt_us_p95`, `rtt_us_p99`, `rtt_us_p999`, `rtt_us_max`, `rtt_count`
- **Status:** available
- **Cost:** as `percentile_estimate`
- **Check:** `percentiles_monotone`, `percentile_reference`
- **Headline:** yes

### `tail_confirmation_time`

Percentiles of the time to the confirmation of receipt.

- **Unit:** microseconds
- **Measured:** peer (sender)
- **Names:** `confirm_us_p50`, `confirm_us_p90`, `confirm_us_p95`, `confirm_us_p99`, `confirm_us_p999`, `confirm_us_max`, `confirm_count`
- **Status:** available
- **Cost:** as `percentile_estimate`
- **Check:** `percentiles_monotone`, `percentile_reference`

### `tail_oneway_time`

Percentiles of the one-way time (same host only).

- **Unit:** microseconds
- **Measured:** peer (receiver)
- **Names:** `oneway_us_p50`, `oneway_us_p90`, `oneway_us_p95`, `oneway_us_p99`, `oneway_us_p999`, `oneway_us_max`, `oneway_count`
- **Status:** available
- **Cost:** as `percentile_estimate`
- **Check:** `percentiles_monotone`, `percentile_reference`

### `tail_library_latency`

Percentiles of the library's own timings (`queue_wait`, `confirm`, `network`, `receive_wait`, see `delivery_confirmation_time`) per peer and over all peers, in the statistics document, so that an application that is not `mdp_peer` can read them. Zero everywhere, with `latency_histograms` false, when the histograms are off.

- **Unit:** nanoseconds
- **Measured:** library
- **Names:** `latency_histograms`, `latency`, `queue_wait`, `confirm`, `network`, `receive_wait`, `count`, `p50_ns`, `p95_ns`, `p99_ns`, `p999_ns`, `max_ns`
- **Status:** available
- **Cost:** as `delivery_confirmation_time`; reading a snapshot walks 512 buckets per histogram
- **Check:** `library_latency_consistent`, `percentile_reference`, `histogram_concurrent`
