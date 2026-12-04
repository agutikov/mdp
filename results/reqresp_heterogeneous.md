# reqresp_heterogeneous

Class `unknown`; sweep file `tools/bench/sweeps/reqresp_heterogeneous.toml`; varied parameter `value`; primary metric none.

Mode: orientation numbers included (`--orientation`). Runs: 0 in the numbers, 0 excluded, 40 not run, 0 damaged.

## Environment fingerprint

No run is in the numbers; what the runs read ran on.

No run of this page has a readable fingerprint.

## Points

One row per variant and value: the median of the repeats that count, their smallest and largest, the interquartile range, and the spread by the sweep's own statistic (range / median, limit 25 %). A point with no eligible run has no numbers.

## Comparison with the reference variant

No variant has numbers beside a reference at the same value.

## Runs not in the numbers

Listed, never hidden, never in a median.

| run | kind | reasons |
| --- | --- | --- |
| tcp_framed.heterogeneous=loss_mix.r1.427fc79e9e | not run | refused: heterogeneous recipe 'loss_mix' needs one network path per peer, and tools/env builds one pair of namespaces: needs owner environment (O-067) |
| tcp_framed.heterogeneous=loss_mix.r2.729d58c292 | not run | refused: heterogeneous recipe 'loss_mix' needs one network path per peer, and tools/env builds one pair of namespaces: needs owner environment (O-067) |
| tcp_framed.heterogeneous=loss_mix.r3.331b424179 | not run | refused: heterogeneous recipe 'loss_mix' needs one network path per peer, and tools/env builds one pair of namespaces: needs owner environment (O-067) |
| tcp_framed.heterogeneous=loss_mix.r4.92cf27c039 | not run | refused: heterogeneous recipe 'loss_mix' needs one network path per peer, and tools/env builds one pair of namespaces: needs owner environment (O-067) |
| tcp_framed.heterogeneous=loss_mix.r5.ced02fedd1 | not run | refused: heterogeneous recipe 'loss_mix' needs one network path per peer, and tools/env builds one pair of namespaces: needs owner environment (O-067) |
| tcp_framed.heterogeneous=none.r1.16327c3b5d | not run | refused: needs owner environment (O-067): tools/env/netns.sh --mtu 9000 check differs (exit 1): FAIL: namespace mdp-a is absent |
| tcp_framed.heterogeneous=none.r2.d6e87f5ff2 | not run | refused: needs owner environment (O-067): tools/env/netns.sh --mtu 9000 check differs (exit 1): FAIL: namespace mdp-a is absent |
| tcp_framed.heterogeneous=none.r3.e955eeb060 | not run | refused: needs owner environment (O-067): tools/env/netns.sh --mtu 9000 check differs (exit 1): FAIL: namespace mdp-a is absent |
| tcp_framed.heterogeneous=none.r4.e2757538b1 | not run | refused: needs owner environment (O-067): tools/env/netns.sh --mtu 9000 check differs (exit 1): FAIL: namespace mdp-a is absent |
| tcp_framed.heterogeneous=none.r5.d1a9fc7c68 | not run | refused: needs owner environment (O-067): tools/env/netns.sh --mtu 9000 check differs (exit 1): FAIL: namespace mdp-a is absent |
| tcp_framed.heterogeneous=rtt_mix.r1.eacc2d3249 | not run | refused: heterogeneous recipe 'rtt_mix' needs one network path per peer, and tools/env builds one pair of namespaces: needs owner environment (O-067) |
| tcp_framed.heterogeneous=rtt_mix.r2.bf8311657f | not run | refused: heterogeneous recipe 'rtt_mix' needs one network path per peer, and tools/env builds one pair of namespaces: needs owner environment (O-067) |
| tcp_framed.heterogeneous=rtt_mix.r3.1fd573b8cb | not run | refused: heterogeneous recipe 'rtt_mix' needs one network path per peer, and tools/env builds one pair of namespaces: needs owner environment (O-067) |
| tcp_framed.heterogeneous=rtt_mix.r4.1053f33b39 | not run | refused: heterogeneous recipe 'rtt_mix' needs one network path per peer, and tools/env builds one pair of namespaces: needs owner environment (O-067) |
| tcp_framed.heterogeneous=rtt_mix.r5.6461ab9abd | not run | refused: heterogeneous recipe 'rtt_mix' needs one network path per peer, and tools/env builds one pair of namespaces: needs owner environment (O-067) |
| tcp_framed.heterogeneous=slow_peer.r1.3ab95c62c1 | not run | refused: heterogeneous recipe 'slow_peer' needs one network path per peer, and tools/env builds one pair of namespaces: needs owner environment (O-067) |
| tcp_framed.heterogeneous=slow_peer.r2.d7fd8fab5f | not run | refused: heterogeneous recipe 'slow_peer' needs one network path per peer, and tools/env builds one pair of namespaces: needs owner environment (O-067) |
| tcp_framed.heterogeneous=slow_peer.r3.12537b4748 | not run | refused: heterogeneous recipe 'slow_peer' needs one network path per peer, and tools/env builds one pair of namespaces: needs owner environment (O-067) |
| tcp_framed.heterogeneous=slow_peer.r4.2027310507 | not run | refused: heterogeneous recipe 'slow_peer' needs one network path per peer, and tools/env builds one pair of namespaces: needs owner environment (O-067) |
| tcp_framed.heterogeneous=slow_peer.r5.bb81463cbf | not run | refused: heterogeneous recipe 'slow_peer' needs one network path per peer, and tools/env builds one pair of namespaces: needs owner environment (O-067) |
| unoptimized.heterogeneous=loss_mix.r1.bd70952d74 | not run | refused: heterogeneous recipe 'loss_mix' needs one network path per peer, and tools/env builds one pair of namespaces: needs owner environment (O-067) |
| unoptimized.heterogeneous=loss_mix.r2.d3285d0b92 | not run | refused: heterogeneous recipe 'loss_mix' needs one network path per peer, and tools/env builds one pair of namespaces: needs owner environment (O-067) |
| unoptimized.heterogeneous=loss_mix.r3.0446b423cb | not run | refused: heterogeneous recipe 'loss_mix' needs one network path per peer, and tools/env builds one pair of namespaces: needs owner environment (O-067) |
| unoptimized.heterogeneous=loss_mix.r4.af9705d092 | not run | refused: heterogeneous recipe 'loss_mix' needs one network path per peer, and tools/env builds one pair of namespaces: needs owner environment (O-067) |
| unoptimized.heterogeneous=loss_mix.r5.8dcadbf671 | not run | refused: heterogeneous recipe 'loss_mix' needs one network path per peer, and tools/env builds one pair of namespaces: needs owner environment (O-067) |
| unoptimized.heterogeneous=none.r1.34d675a7fd | not run | refused: needs owner environment (O-067): tools/env/netns.sh --mtu 9000 check differs (exit 1): FAIL: namespace mdp-a is absent |
| unoptimized.heterogeneous=none.r2.9abf068eec | not run | refused: needs owner environment (O-067): tools/env/netns.sh --mtu 9000 check differs (exit 1): FAIL: namespace mdp-a is absent |
| unoptimized.heterogeneous=none.r3.47f687f6bb | not run | refused: needs owner environment (O-067): tools/env/netns.sh --mtu 9000 check differs (exit 1): FAIL: namespace mdp-a is absent |
| unoptimized.heterogeneous=none.r4.4f23b52b4a | not run | refused: needs owner environment (O-067): tools/env/netns.sh --mtu 9000 check differs (exit 1): FAIL: namespace mdp-a is absent |
| unoptimized.heterogeneous=none.r5.90a1661b7a | not run | refused: needs owner environment (O-067): tools/env/netns.sh --mtu 9000 check differs (exit 1): FAIL: namespace mdp-a is absent |
| unoptimized.heterogeneous=rtt_mix.r1.82dfd3ad2e | not run | refused: heterogeneous recipe 'rtt_mix' needs one network path per peer, and tools/env builds one pair of namespaces: needs owner environment (O-067) |
| unoptimized.heterogeneous=rtt_mix.r2.76c72a0731 | not run | refused: heterogeneous recipe 'rtt_mix' needs one network path per peer, and tools/env builds one pair of namespaces: needs owner environment (O-067) |
| unoptimized.heterogeneous=rtt_mix.r3.4372e723b8 | not run | refused: heterogeneous recipe 'rtt_mix' needs one network path per peer, and tools/env builds one pair of namespaces: needs owner environment (O-067) |
| unoptimized.heterogeneous=rtt_mix.r4.586bf47a3a | not run | refused: heterogeneous recipe 'rtt_mix' needs one network path per peer, and tools/env builds one pair of namespaces: needs owner environment (O-067) |
| unoptimized.heterogeneous=rtt_mix.r5.9315676a1f | not run | refused: heterogeneous recipe 'rtt_mix' needs one network path per peer, and tools/env builds one pair of namespaces: needs owner environment (O-067) |
| unoptimized.heterogeneous=slow_peer.r1.3dc5b96893 | not run | refused: heterogeneous recipe 'slow_peer' needs one network path per peer, and tools/env builds one pair of namespaces: needs owner environment (O-067) |
| unoptimized.heterogeneous=slow_peer.r2.d6d020cb92 | not run | refused: heterogeneous recipe 'slow_peer' needs one network path per peer, and tools/env builds one pair of namespaces: needs owner environment (O-067) |
| unoptimized.heterogeneous=slow_peer.r3.cdb8bac74c | not run | refused: heterogeneous recipe 'slow_peer' needs one network path per peer, and tools/env builds one pair of namespaces: needs owner environment (O-067) |
| unoptimized.heterogeneous=slow_peer.r4.2b7d874494 | not run | refused: heterogeneous recipe 'slow_peer' needs one network path per peer, and tools/env builds one pair of namespaces: needs owner environment (O-067) |
| unoptimized.heterogeneous=slow_peer.r5.a62f141783 | not run | refused: heterogeneous recipe 'slow_peer' needs one network path per peer, and tools/env builds one pair of namespaces: needs owner environment (O-067) |
