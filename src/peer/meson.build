peer_sources = ['main.cc']

# Public headers only (see the top-level meson.build).
executable('mdp_peer', peer_sources,
    cpp_args: werror_args + public_inc_args,
    link_with: mdp_lib,
    dependencies: external_deps
)
