# Tail latency

The percentiles of each latency kind: p50, p90, p99, p99.9 and the maximum, and how far the estimate can be from the true percentile.

A percentile is taken from a log-linear histogram of the samples (8 sub-buckets per power of two, in nanoseconds). The estimate of the $q$-quantile of $n$ samples is the upper bound of the bucket that holds the sample of rank $\lfloor qn \rfloor$ in sorted order, capped by the maximum:

$$ x_{(\lfloor qn \rfloor)} \;\le\; \hat{x}_q \;<\; \tfrac{9}{8}\, x_{(\lfloor qn \rfloor)} \qquad (x_{(\lfloor qn \rfloor)} \ge 8 \text{ ns}) $$

below 8 ns it is exact. The estimate never undershoots and overshoots by less than 12.5 %; percentiles do not decrease with $q$; the maximum is exact. A tail percentile needs enough samples: p99.9 of 1000 samples or fewer is the maximum.

### `percentile_estimate`

The estimate defined above, for any of the kinds. The bound is held against an exact sorted reference on seeded uniform, two-cluster and heavy-tailed data.

- **Unit:** nanoseconds (the summary shows microseconds)
- **Measured:** peer
- **Names:** none
- **Status:** available
- **Cost:** one histogram insertion per sample, fixed memory
- **Check:** `percentile_reference`

### `tail_rtt`

Percentiles of the round trip time.

- **Unit:** microseconds
- **Measured:** peer (requester)
- **Names:** `rtt_us_p50`, `rtt_us_p90`, `rtt_us_p99`, `rtt_us_p999`, `rtt_us_max`, `rtt_count`
- **Status:** partly
- **Missing:** the 95th percentile (the summary has p50, p90, p99, p99.9 and the maximum)
- **Cost:** as `percentile_estimate`
- **Check:** `percentiles_monotone`, `percentile_reference`
- **Headline:** yes

### `tail_confirmation_time`

Percentiles of the time to the confirmation of receipt.

- **Unit:** microseconds
- **Measured:** peer (sender)
- **Names:** `confirm_us_p50`, `confirm_us_p90`, `confirm_us_p99`, `confirm_us_p999`, `confirm_us_max`, `confirm_count`
- **Status:** partly
- **Missing:** the 95th percentile
- **Cost:** as `percentile_estimate`
- **Check:** `percentiles_monotone`, `percentile_reference`

### `tail_oneway_time`

Percentiles of the one-way time (same host only).

- **Unit:** microseconds
- **Measured:** peer (receiver)
- **Names:** `oneway_us_p50`, `oneway_us_p90`, `oneway_us_p99`, `oneway_us_p999`, `oneway_us_max`, `oneway_count`
- **Status:** partly
- **Missing:** the 95th percentile
- **Cost:** as `percentile_estimate`
- **Check:** `percentiles_monotone`, `percentile_reference`

### `tail_library_latency`

Percentiles of the library's own timings (send call to first transmission, to confirmation event, to delivery event) per peer and over all peers, so that an application that is not `mdp_peer` can read them.

- **Unit:** microseconds
- **Measured:** library
- **Names:** none
- **Status:** not available
- **Missing:** the library keeps no timestamps and no histograms; only the peer measures time
- **Cost:** not yet known
- **Check:** `predicate_delivery_after_confirmation`
