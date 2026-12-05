tests_inc = include_directories('.', '../src/peer')
internal_inc = include_directories('../src/mdp')

foreach t : ['smoke']
    exe = executable('test_' + t, 'test_' + t + '.cc',
        include_directories : [inc, tests_inc],
        cpp_args : werror_args,
        dependencies : external_deps)
    test(t, exe)
endforeach

# Tests of the library through its public header.
foreach t : ['instances', 'lifecycle', 'stats_poll', 'config', 'api', 'reliable', 'lossy', 'large', 'large_invariance', 'filter']
    exe = executable('test_' + t, 'test_' + t + '.cc',
        include_directories : [inc, tests_inc],
        cpp_args : werror_args,
        dependencies : external_deps + [mdp_dep])
    test(t, exe, timeout : 300)
endforeach

# These define sendmmsg()/recvmmsg() or use internal headers.
foreach t : ['errors', 'overflow', 'peer_record', 'sizes']
    exe = executable('test_' + t, 'test_' + t + '.cc',
        include_directories : [inc, tests_inc, internal_inc],
        cpp_args : werror_args,
        dependencies : external_deps + [mdp_dep],
        export_dynamic : true)
    test(t, exe, timeout : 600)
endforeach

# A datagram larger than the MTU is an error: the check, don't-fragment mode, the MTU source, and EMSGSIZE while
# sending (defined in the executable like the failures of test_errors, so it exports its symbols).
test('mtu', executable('test_mtu', 'test_mtu.cc',
        include_directories : [inc, tests_inc, internal_inc],
        cpp_args : werror_args,
        dependencies : external_deps + [mdp_dep],
        export_dynamic : true),
    timeout : 120)

# The stop sequence: closing, the closing notice, the linger, the application's drain, invariance under faults.
test('stop_sequence', executable('test_stop', 'test_stop.cc',
        include_directories : [inc, tests_inc, internal_inc],
        cpp_args : werror_args,
        dependencies : external_deps + [mdp_dep]),
    timeout : 600)

# Peer used by the invariance harness (see tools/invariance/run.py).
executable('helper_peer', 'helper_peer.cc',
    include_directories : [inc, include_directories('../src/peer')],
    cpp_args : werror_args,
    dependencies : external_deps + [mdp_dep])

# Timing: latency histograms and the message trace of a pair of instances, the concurrent histogram, and
# the two instances polled under load (also under the thread sanitizer).
test('timing', executable('test_timing', 'test_timing.cc',
        include_directories : [inc, tests_inc],
        cpp_args : werror_args,
        dependencies : external_deps + [mdp_dep]),
    timeout : 300)

# What a confirmation entry costs in memory, the number the bounded-memory verdict of mdp_peer explains the receiver's
# memory with (this executable replaces operator new with a counting one).
test('confirmation_cost', executable('test_confirmation_cost', 'test_confirmation_cost.cc',
        include_directories : [inc, tests_inc, internal_inc],
        cpp_args : werror_args,
        dependencies : external_deps + [mdp_dep, peer_common_dep]),
    timeout : 60)

# The timing code allocates nothing per sample, and the library makes the same allocations with the timing on
# or off (this executable replaces operator new with a counting one).
test('timing_alloc', executable('test_timing_alloc', 'test_timing_alloc.cc',
        include_directories : [inc, tests_inc, internal_inc],
        cpp_args : werror_args,
        dependencies : external_deps + [mdp_dep]),
    timeout : 300)

# Counters and output formats; the output files are checked by a python script
# against the generated schema.
stats_exe = executable('test_stats', 'test_stats.cc',
    include_directories : [inc, tests_inc, internal_inc],
    cpp_args : werror_args,
    dependencies : external_deps + [mdp_dep])
test('stats', stats_exe, timeout : 300,
    args : [meson.current_build_dir(), files('check_stats_output.py'), files('../docs/stats-schema.json')])

# Log levels and per-instance loggers.
logging_exe = executable('test_logging', 'test_logging.cc',
    include_directories : [inc, tests_inc, internal_inc],
    cpp_args : werror_args + trace_args,
    dependencies : external_deps + [mdp_dep])
test('logging', logging_exe, timeout : 120)

# Wire format on fixed byte vectors, parsing rules, buffer class.
foreach t : ['wire', 'buffer', 'malformed', 'windows', 'blocks', 'properties', 'reassembly', 'size_model', 'restart', 'recovery']
    exe = executable('test_' + t, 'test_' + t + '.cc',
        include_directories : [inc, tests_inc, internal_inc],
        cpp_args : werror_args,
        dependencies : external_deps + [mdp_dep])
    test(t, exe, timeout : (t == 'properties' or t == 'size_model' or t == 'restart' ? 600 : 60)) # the property and size runs are slow under TSan
endforeach

# The full size x loss x datagram size grid of messages larger than one packet:
#   meson test -C build --suite heavy
test('large_heavy', executable('test_large_heavy', 'test_large.cc',
        include_directories : [inc, tests_inc],
        cpp_args : werror_args,
        dependencies : external_deps + [mdp_dep]),
    args : ['--heavy'], timeout : 3600, suite : ['heavy'])

# The largest message at 4 KiB and 8 KiB blocks (127.5 MiB and 511 MiB):
#   meson test -C build --suite heavy
test('size_model_heavy', executable('test_size_model_heavy', 'test_size_model.cc',
        include_directories : [inc, tests_inc, internal_inc],
        cpp_args : werror_args,
        dependencies : external_deps + [mdp_dep]),
    args : ['--heavy'], timeout : 3600, suite : ['heavy'])

# The full loss/duplication/reordering matrix with 100k messages per case:
#   meson test -C build --suite heavy
test('lossy_heavy', executable('test_lossy_heavy', 'test_lossy.cc',
        include_directories : [inc, tests_inc],
        cpp_args : werror_args,
        dependencies : external_deps + [mdp_dep]),
    args : ['--heavy'], timeout : 3600, suite : ['heavy'])

# The oracle itself: a receive recorded before its send is the same verdict as the other order.
test('oracle', executable('test_oracle', 'test_oracle.cc',
        include_directories : [inc, tests_inc],
        cpp_args : werror_args),
    timeout : 60)

# mdp_peer: its pieces, and its scenarios on loopback (run_peer_tests.py runs
# processes and checks their JSON and CSV against the generated schemas).
peer_units = executable('test_peer_units', 'peer/test_peer_units.cc',
    include_directories : [inc, tests_inc],
    cpp_args : werror_args,
    link_with : [peer_core],
    dependencies : external_deps + [mdp_dep])
test('peer_units', peer_units, timeout : 60)
# The run-level verdicts: every rule, the memory and clock series, the JSON round trip, and the receiver's accounting
# against the oracle.
test('verdicts', executable('test_verdicts', 'peer/test_verdicts.cc',
        include_directories : [inc, tests_inc],
        cpp_args : werror_args,
        link_with : [peer_core],
        dependencies : external_deps + [mdp_dep]),
    timeout : 120)
test('peer', find_program('python3'), timeout : 900,
    args : [files('peer/run_peer_tests.py'), mdp_peer_exe,
            files('../docs/peer-summary-schema.json'), files('../docs/stats-schema.json')],
    depends : [mdp_peer_exe])

# The baselines of tools/bench (udp_mmsg, tcp_framed, iperf2): both profiles, one-way and request/response, every flag, a
# corrupted byte caught, the run record of each, the iperf2 parser and its absence. Counts and verdicts only, no timing.
test('bench', find_program('python3'), timeout : 600,
    args : [files('bench/run_bench_tests.py'), udp_mmsg_exe, tcp_framed_exe, mdp_peer_exe],
    depends : [udp_mmsg_exe, tcp_framed_exe, mdp_peer_exe])

# The benchmark runner (tools/bench/run.py): orchestration with a stand-in peer of known behaviour (order, pinning, refusals, power
# state, dirty flag, cleanup, resume) and a tiny loopback run of each program whose record is validated. Structure only.
test('bench_runner', find_program('python3'), timeout : 600,
    args : [files('bench/test_runner.py'), mdp_peer_exe, tcp_framed_exe, udp_mmsg_exe],
    depends : [udp_mmsg_exe, tcp_framed_exe, mdp_peer_exe])

# The profile tools (tools/profile): the flame graph's stamp and byte-for-byte rendering, perf script text read into stacks, the
# per-thread arithmetic, the configurations against the sweeps, a battery or low-power host setting a job aside, and one real
# configuration with short windows (files left, command line kept; not with a sanitizer build). Counts and files only.
test('profile_tools', find_program('python3'), timeout : 300,
    args : [files('profile/test_profile_tools.py'), mdp_peer_exe],
    depends : [mdp_peer_exe])

# The loss matrix at the peer with 3000 messages and 12 seeds: meson test -C build --suite heavy
test('peer_loss_heavy', find_program('python3'), timeout : 3600, suite : ['heavy'],
    args : [files('peer/run_peer_tests.py'), mdp_peer_exe,
            files('../docs/peer-summary-schema.json'), files('../docs/stats-schema.json'), '--only', 'loss_matrix_heavy'],
    depends : [mdp_peer_exe])

# A one-way flood of 64-byte messages: the receiver's memory verdict passes: meson test -C build --suite heavy
test('peer_flood_heavy', find_program('python3'), timeout : 3600, suite : ['heavy'],
    args : [files('peer/run_peer_tests.py'), mdp_peer_exe,
            files('../docs/peer-summary-schema.json'), files('../docs/stats-schema.json'), '--only', 'oneway_flood_memory'],
    depends : [mdp_peer_exe])

# Metric catalogue (docs/metrics/): the invariant checks. metrics_selftest breaks counters of
# recorded runs and demands that every check notices; metrics_runs applies the checks to fresh
# loopback runs of mdp_peer; metrics_histogram holds the percentile estimate against an exact
# reference.
test('metrics_selftest', find_program('python3'), timeout : 120,
    args : [files('metrics/selftest.py')])
# -Dcount_allocs=true: a preloadable operator new that counts (tests/count_new.h), for the allocation collector.
# Nothing in the library or in a release build refers to it.
count_allocs_args = []
if get_option('count_allocs')
    count_allocs_lib = shared_library('mdp_count_allocs', 'collect/count_allocs_preload.cc',
        include_directories : tests_inc,
        cpp_args : werror_args)
    count_allocs_args = ['--alloc-lib', count_allocs_lib]
endif
test('metrics_runs', find_program('python3'), timeout : 600,
    args : [files('metrics/run_metrics.py'), mdp_peer_exe] + count_allocs_args,
    depends : [mdp_peer_exe])
test('metrics_histogram', executable('test_histogram_reference', 'metrics/test_histogram_reference.cc',
        include_directories : [inc, tests_inc, include_directories('../src/peer')],
        cpp_args : werror_args,
        link_with : [peer_core],
        dependencies : external_deps + [mdp_dep]),
    timeout : 120)

# Collectors of tools/collect: per-thread CPU against a pinned busy thread, kernel counters against a socket overrun,
# the fingerprint, the derived figures, and a real pair of mdp_peer on loopback. collect_allocs runs only in a
# -Dcount_allocs=true build.
collect_python = find_program('python3')
foreach t : ['threads', 'kernel', 'fingerprint', 'figures']
    test('collect_' + t, collect_python, timeout : 120,
        args : [files('collect/test_' + t + '.py')])
endforeach
test('collect_pair', collect_python, timeout : 300,
    args : [files('collect/test_pair.py'), mdp_peer_exe],
    depends : [mdp_peer_exe])
if get_option('count_allocs')
    test('collect_allocs', collect_python, timeout : 300,
        args : [files('collect/test_allocs.py'), mdp_peer_exe, count_allocs_lib],
        depends : [mdp_peer_exe])
endif

# The run record (run.json and series.csv): the committed example of a real run validates, every kind of damage fails, the
# generated field documentation holds what its sources say. The scenarios of the `peer` test put their runs through the same
# validator.
test('run_schema', find_program('python3'), timeout : 120,
    args : [files('run/test_validate_run.py')])

# The diagram generator (tools/gen_diagrams.py) on a small tree: stamps, a seeded stale rendering, a seeded dead
# function name, a thread, mutex or queue missing from the inventory; skipped when dot or plantuml is not installed.
test('diagrams', find_program('python3'), timeout : 300,
    args : [files('diagrams/test_gen_diagrams.py')])

# The verdicts on recorded runs and on those runs changed in the ways a defect would change them (slower, a clock step, a
# series cut short, a limit broken); tools/verify_run.py on files. No timing is asserted.
test('verdict_fixtures', find_program('python3'), timeout : 120,
    args : [files('mutation/check_fixtures.py'), mdp_peer_exe],
    depends : [mdp_peer_exe])

# -Dmutations=true: each mutation of the library and of mdp_peer is caught by the verdict meant for it, and the run is
# ineligible for goodput claims (tests/mutation/run_mutations.py). The default build has no mutation to run.
if get_option('mutations')
    test('mutation', find_program('python3'), timeout : 900,
        args : [files('mutation/run_mutations.py'), mdp_peer_exe],
        depends : [mdp_peer_exe], suite : ['mutation'])
endif
