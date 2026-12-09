tests_inc = include_directories('.')
internal_inc = include_directories('../src/mdp')

foreach t : ['smoke']
    exe = executable('test_' + t, 'test_' + t + '.cc',
        include_directories : [inc, tests_inc],
        cpp_args : werror_args,
        dependencies : external_deps)
    test(t, exe)
endforeach

# Tests of the library through its public header.
foreach t : ['instances', 'lifecycle', 'stats_poll', 'config', 'api', 'batch', 'blocklists', 'copies', 'reliable', 'lossy', 'large', 'large_invariance', 'filter', 'options']
    exe = executable('test_' + t, 'test_' + t + '.cc',
        include_directories : [inc, tests_inc],
        cpp_args : werror_args,
        dependencies : external_deps + [mdp_dep])
    test(t, exe, timeout : 300)
    if t == 'copies'
        copies_exe = exe
    endif
endforeach

# These define sendmmsg()/recvmmsg() or use internal headers.
foreach t : ['errors', 'overflow', 'peer_record', 'send_order', 'sizes', 'pacing', 'memory_plan']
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

# Equal datagrams to one peer as one message with UDP_SEGMENT: the rules of the kernel for it, the same messages either way.
test('segmentation', executable('test_segmentation', 'test_segmentation.cc',
        include_directories : [inc, tests_inc, internal_inc],
        cpp_args : werror_args,
        dependencies : external_deps + [mdp_dep],
        export_dynamic : true),
    timeout : 180)

# send() held between its test of "stopping" and the queueing while the context stops (this executable replaces
# operator new[], so it exports its symbols).
test('send_seal', executable('test_send_seal', 'test_send_seal.cc',
        include_directories : [inc, tests_inc],
        cpp_args : werror_args,
        dependencies : external_deps + [mdp_dep],
        export_dynamic : true),
    timeout : 120)

# Many application threads on two instances at once, with a stop at a random time (also under the thread sanitizer).
stress_exe = executable('test_stress', 'test_stress.cc',
    include_directories : [inc, tests_inc],
    cpp_args : werror_args,
    dependencies : external_deps + [mdp_dep])
test('stress', stress_exe, timeout : 600)
test('stress_heavy', stress_exe, args : ['400'], suite : 'heavy', timeout : 3600)

# The stop sequence: closing, the closing notice, the linger, the application's drain, invariance under faults.
test('stop_sequence', executable('test_stop', 'test_stop.cc',
        include_directories : [inc, tests_inc, internal_inc],
        cpp_args : werror_args,
        dependencies : external_deps + [mdp_dep]),
    timeout : 600)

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

# The message slots and delivery blocks: no allocation in the engines once warm, slots given back by every end of a
# message and not written while a round points into them (this executable replaces operator new with a counting one).
test('data_path', executable('test_data_path', 'test_data_path.cc',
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
foreach t : ['wire', 'buffer', 'malformed', 'windows', 'sender_window', 'receiver_window', 'blocks', 'properties', 'reassembly', 'size_model', 'restart', 'recovery', 'wake']
    exe = executable('test_' + t, 'test_' + t + '.cc',
        include_directories : [inc, tests_inc, internal_inc],
        cpp_args : werror_args,
        dependencies : external_deps + [mdp_dep])
    test(t, exe, timeout : (t == 'properties' or t == 'size_model' or t == 'restart' or t == 'sender_window' ? 600 : 60)) # these are slow under a sanitizer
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

# The generated documentation is what its sources say, and the diagrams are rendered from their sources.
python = find_program('python3')
foreach g : ['gen_config_docs', 'gen_stats_schema', 'gen_diagrams', 'check_options_page', 'check_payload_copies']
    test(g, python, timeout : 300, args : [files('../tools/' + g + '.py'), '--check'])
endforeach

# The diagram generator (tools/gen_diagrams.py) on a small tree: stamps, a seeded stale rendering, a seeded dead
# function name, a thread, mutex or queue missing from the inventory; skipped when dot or plantuml is not installed.
test('diagrams', python, timeout : 300,
    args : [files('diagrams/test_gen_diagrams.py')])

# The mutations of the library that the copy test catches (src/mdp/mutation.h): in a build made with -Dmutations=true the test
# passes with none selected and fails with copy_on_commit.
if get_option('mutations')
    test('mutation_copies', python, timeout : 600,
        args : [files('mutation_copies.py'), copies_exe])
endif
