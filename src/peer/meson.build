# Everything but main() is a static library, so that the tests can use the pieces.
# Public headers only (see the top-level meson.build).
# The parts that know nothing of the library (the test payload, its verification, the summary and the verdicts, the CPU
# and memory readers): the benchmark baselines of tools/bench use them too.
peer_common = static_library('mdp_peer_common',
    ['payload.cc', 'verifier.cc', 'summary.cc', 'cpu.cc', 'verdicts.cc', 'sampler.cc'],
    cpp_args : werror_args + mutation_args,
    dependencies : external_deps)
peer_common_dep = declare_dependency(link_with : peer_common, include_directories : include_directories('.'))

peer_core = static_library('mdp_peer_core',
    ['options.cc', 'series.cc', 'runner.cc'],
    cpp_args : werror_args + public_inc_args + mutation_args,
    link_with : peer_common,
    dependencies : external_deps)

mdp_peer_exe = executable('mdp_peer', 'main.cc',
    cpp_args : werror_args + public_inc_args + mutation_args,
    link_with : [peer_core, mdp_lib],
    dependencies : external_deps
)
