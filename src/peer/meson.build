# Everything but main() is a static library, so that the tests can use the pieces.
# Public headers only (see the top-level meson.build).
peer_core = static_library('mdp_peer_core',
    ['options.cc', 'payload.cc', 'verifier.cc', 'summary.cc', 'cpu.cc', 'verdicts.cc', 'series.cc', 'runner.cc'],
    cpp_args : werror_args + public_inc_args + mutation_args,
    dependencies : external_deps)

mdp_peer_exe = executable('mdp_peer', 'main.cc',
    cpp_args : werror_args + public_inc_args + mutation_args,
    link_with : [peer_core, mdp_lib],
    dependencies : external_deps
)
