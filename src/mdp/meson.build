lib_sources = files('batch.cc', 'context.cc', 'engine.cc', 'wake.cc', 'stats.cc', 'timing.cc', 'peer.cc', 'messaging.cc', 'config.cc', 'receiver.cc', 'sender.cc', 'wire.cc', 'sender_window.cc', 'receiver_window.cc', 'filter.cc', 'mtu.cc', 'memory.cc', 'memory_plan.cc')


mdp_lib = library('mdp', lib_sources,
                        include_directories : inc,
                        cpp_args : src_args + trace_args + mutation_args,
                        link_args : cxx.get_supported_link_arguments('-Wl,-Bsymbolic-functions'),
                        dependencies : external_deps,
                        version : meson.project_version(),
                        soversion : '0',
                        install : true)

mdp_dep = declare_dependency(link_with: mdp_lib, include_directories: inc, dependencies: [spdlog_dep])
meson.override_dependency('mdp', mdp_dep)

pkg = import('pkgconfig')
pkg.generate(mdp_lib,
    name : 'mdp',
    description : 'Message Delivery Protocol: messages over UDP',
    requires : ['spdlog'])
