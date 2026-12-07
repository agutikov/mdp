lib_sources = files('context.cc', 'stats.cc', 'timing.cc', 'peer.cc', 'messaging.cc', 'config.cc', 'receiver.cc', 'sender.cc', 'wire.cc', 'sender_window.cc', 'receiver_window.cc', 'payload_pool.cc', 'filter.cc', 'mtu.cc')


mdp_lib = library('mdp', lib_sources,
                        include_directories : inc,
                        cpp_args : src_args + trace_args + mutation_args,
                        dependencies : external_deps,
                        link_args : allocator_link_args,
                        version : meson.project_version(),
                        soversion : '0',
                        install : true)

mdp_dep = declare_dependency(link_with: mdp_lib, include_directories: inc, dependencies: [spdlog_dep],
                             link_args: allocator_link_args)
meson.override_dependency('mdp', mdp_dep)

pkg = import('pkgconfig')
pkg.generate(mdp_lib,
    name : 'mdp',
    description : 'Message Delivery Protocol: messages over UDP',
    requires : ['spdlog'],
    libraries : allocator_link_args)
