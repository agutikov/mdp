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
foreach t : ['errors', 'overflow']
    exe = executable('test_' + t, 'test_' + t + '.cc',
        include_directories : [inc, tests_inc, internal_inc],
        cpp_args : werror_args,
        dependencies : external_deps + [mdp_dep],
        export_dynamic : true)
    test(t, exe, timeout : 600)
endforeach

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

# mdp_peer: its pieces, and its scenarios on loopback (run_peer_tests.py runs
# processes and checks their JSON and CSV against the generated schemas).
peer_units = executable('test_peer_units', 'peer/test_peer_units.cc',
    include_directories : [inc, tests_inc],
    cpp_args : werror_args,
    link_with : [peer_core],
    dependencies : external_deps + [mdp_dep])
test('peer_units', peer_units, timeout : 60)
test('peer', find_program('python3'), timeout : 900,
    args : [files('peer/run_peer_tests.py'), mdp_peer_exe,
            files('../docs/peer-summary-schema.json'), files('../docs/stats-schema.json')],
    depends : [mdp_peer_exe])

# Metric catalogue (docs/metrics/): the invariant checks. metrics_selftest breaks counters of
# recorded runs and demands that every check notices; metrics_runs applies the checks to fresh
# loopback runs of mdp_peer; metrics_histogram holds the percentile estimate against an exact
# reference.
test('metrics_selftest', find_program('python3'), timeout : 120,
    args : [files('metrics/selftest.py')])
test('metrics_runs', find_program('python3'), timeout : 600,
    args : [files('metrics/run_metrics.py'), mdp_peer_exe],
    depends : [mdp_peer_exe])
test('metrics_histogram', executable('test_histogram_reference', 'metrics/test_histogram_reference.cc',
        include_directories : [inc, tests_inc, include_directories('../src/peer')],
        cpp_args : werror_args,
        link_with : [peer_core],
        dependencies : external_deps + [mdp_dep]),
    timeout : 120)
