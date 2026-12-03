
lib_sources = files('context.cc', 'stats.cc', 'timing.cc', 'peer.cc', 'messaging.cc', 'config.cc', 'receiver.cc', 'sender.cc', 'wire.cc', 'sender_window.cc', 'receiver_window.cc', 'filter.cc', 'mtu.cc')


mdp_lib = shared_library('mdp', lib_sources,
                        include_directories : inc,
                        cpp_args : werror_args + trace_args + mutation_args,
                        dependencies : external_deps)

mdp_dep = declare_dependency(link_with: mdp_lib, include_directories: inc, dependencies: [spdlog_dep])
