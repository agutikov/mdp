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
foreach t : ['instances', 'lifecycle']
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
    include_directories : [inc],
    cpp_args : werror_args,
    dependencies : external_deps + [mdp_dep])
