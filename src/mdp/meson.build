
lib_sources = files('context.cc', 'stats.cc', 'peer.cc', 'receiver.cc', 'sender.cc')


mdp_lib = shared_library('mdp', lib_sources,
                        include_directories : inc,
                        cpp_args : werror_args,
                        dependencies : external_deps)

mdp_dep = declare_dependency(link_with: mdp_lib, include_directories: inc)
