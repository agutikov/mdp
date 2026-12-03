# The baselines of the benchmarks: raw UDP with sendmmsg/recvmmsg and length-prefixed TCP. They speak the test payload of
# src/peer and write the summary, the statistics, the series and the verdicts of mdp_peer, and link none of the library
# (tools/check_baselines.sh). Built with the tree; their self-tests are tests/bench.
bench_common = static_library('bench_common', 'bench_common.cc',
    cpp_args : werror_args + public_inc_args,
    dependencies : [peer_common_dep, thread_dep])
bench_dep = declare_dependency(link_with : bench_common, include_directories : include_directories('.'),
    dependencies : [peer_common_dep, thread_dep])

udp_mmsg_exe = executable('udp_mmsg', 'udp_mmsg.cc',
    cpp_args : werror_args + public_inc_args,
    dependencies : [bench_dep])
tcp_framed_exe = executable('tcp_framed', 'tcp_framed.cc',
    cpp_args : werror_args + public_inc_args,
    dependencies : [bench_dep])
