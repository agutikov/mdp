# State and label of every number

Label of every number: **orientation only, profile=balanced, governor=powersave**. Stage pages this section corresponds to: S1, S9.

## The run

| what | value |
| --- | --- |
| label of every number | orientation only, profile=balanced, governor=powersave |
| profile of the suite | full |
| variants | all |
| build under test | unoptimized, commit `5ad1091fd181` |
| reference build | `5ad1091fd181`, library tree unchanged |
| compiler, flags | fixture-gcc 1.0; -O3 -DNDEBUG |
| manifest | `<MANIFEST>` |
| validation of the harness | **not taken**: none of the 7 checks ran in this directory (not selected) |
| host at the start | mains power yes, platform profile balanced, governor powersave, turbo on |

Items: 93 not selected, 9 ran.

## The state of the runs of each sweep

The fingerprint of the counted runs, by sweep (`tables/<sweep>.csv`, columns `fingerprint`, `commit`): no row pools two states.

| sweep | states of the runs | commits |
| --- | --- | --- |
| cores_iops | power profile balanced, mains on; governor powersave x8 | 0123456789ab |
| msgsize_bulk | power profile balanced, mains on; governor powersave x8 | 0123456789ab, 0123456789ab+fedcba987654 |
| msgsize_iops | power profile balanced, mains on; governor powersave x8 | 0123456789ab |
| reqresp_cores | power profile balanced, mains on; governor powersave x8 | 0123456789ab |
| reqresp_outstanding_mtu9000 | power profile balanced, mains on; governor powersave x8 | 0123456789ab |

## The check of the data directory

```
check <DATA>  manifest <MANIFEST> (matches)  profile full  label: orientation only, profile=balanced, governor=powersave

item                                   outcome       runs
build                                  not selected
env-capture                            not selected
validate-placement                     not selected
validate-netem                         not selected
validate-loss                          not selected
validate-calibrate                     not selected
validate-warmup                        not selected
validate-repro                         not selected
validate-noise                         not selected
drift-start                            ran           0
msgsize_iops                           ran           0
msgsize_bulk                           ran           0
cores_iops                             ran           0
reqresp_cores                          ran           0
noise-take-b                           ran           0
noise-take-c                           ran           0
msgsize_bulk_large                     not selected
tcp_buffer_iops                        not selected
reqresp_outstanding_mtu9000            ran           0
reqresp_outstanding_mtu1500            not selected
reqresp_write_outstanding              not selected
reqresp_read_outstanding               not selected
reqresp_size                           not selected
reqresp_size_boundary                  not selected
blocksize_iops                         not selected
blocksize_bulk                         not selected
msgsize_bulk_8k                        not selected
cores_iops-original                    not selected
pattern_oneway                         not selected
reqresp_loss                           not selected
reqresp_burst_loss                     not selected
reqresp_mixed_transfer_64mib           not selected
reqresp_mixed_transfer_256mib          not selected
reqresp_mixed_loss                     not selected
loss_wide                              not selected
loss_wide_shim                         not selected
loss_wide_shim-raw-udp                 not selected
reqresp_offered_load                   not selected
offered_load_iops                      not selected
reqresp_fairness_overload              not selected
reqresp_incast                         not selected
peers_iops                             not selected
peers_iops-udp_mmsg                    not selected
peers_iops-udp_mmsg-many               not selected
reqresp_topology                       not selected
reqresp_topology-tcp_framed            not selected
reqresp_topology-tcp_framed-fanout     not selected
topology_iops                          not selected
topology_iops-baselines                not selected
topology_iops-baselines-fanout         not selected
eviction-probe                         not selected
reqresp_recovery_burst                 not selected
reqresp_outage                         not selected
reqresp_hold_message                   not selected
reqresp_duplication                    not selected
reqresp_reordering                     not selected
reqresp_peer_restart                   not selected
peer_restart_oneway                    not selected
reqresp_rtt                            not selected
reqresp_loss_netns                     not selected
loss_wide_netns                        not selected
reqresp_heterogeneous                  not selected
mtu_netns                              not selected
reqresp_outstanding_netns              not selected
offload_iops                           not selected
reqresp_offload                        not selected
sockbuf_iops                           not selected
reqresp_sockbuf                        not selected
reqresp_outstanding_physical           not selected
profile-reqresp_open1                  not selected
profile-reqresp_open64                 not selected
profile-reqresp_open1024               not selected
profile-reqresp_open1024_nohist        not selected
profile-reqresp_open1024_delivered1    not selected
profile-reqresp_mtu1500_open2048       not selected
profile-reqresp_cores1                 not selected
profile-reqresp_cores4                 not selected
profile-oneway_cores1                  not selected
profile-oneway_cores4                  not selected
profile-oneway_cores4_nohist           not selected
profile-oneway_cores4_delivered1       not selected
profile-oneway_cores4_window1k         not selected
profile-oneway_cores4_window16k        not selected
profile-oneway_senders16               not selected
profile-oneway_senders16_nohist        not selected
profile-oneway_senders16_delivered1    not selected
profile-oneway_load100                 not selected
profile-oneway_overload                not selected
profile-oneway_overload.cpus8          not selected
profile-bulk_1mib_1k                   not selected
profile-bulk_1mib_8k                   not selected
profile-bulk_4mib_1k                   not selected
profile-bulk_4mib_1k_window4           not selected
profile-bulk_1mib_4k_bound7            not selected
profile-reassembly_bound               not selected
profile-reassembly_bound_1mib          not selected
profile-loss_oneway_0                  not selected
profile-loss_oneway_1pct               not selected
profile-loss_oneway_1pct_timeout20ms   not selected
profile-loss_reqresp_1pct              not selected
profile-loss_reqresp_1pct_timeout20ms  not selected
drift-end                              ran           0

102 items: 93 not selected, 9 ran
check: ok, exit 0
```
