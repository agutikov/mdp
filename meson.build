project('mdp', ['c', 'cpp'],
    version: '0.1',
    license: 'MIT',
    default_options: ['cpp_std=c++23', 'buildtype=release'])


thread_dep = dependency('threads')
#boost_po_dep = dependency('boost', modules: ['program_options'])
#boost_dep = dependency('boost')

cxx = meson.get_compiler('cpp')

assert(cxx.has_header('asio.hpp'), 'Asio required, please install e.g. "apt install libasio-dev"')

#assert(cxx.has_header('google/dense_hash_set'), 'google sparsehash required, please install e.g. "apt install libsparsehash-dev"')

#judy_lib_dep = declare_dependency(link_args: '-lJudy')
#assert(cxx.has_header('Judy.h'), 'judy array headers required, please install e.g. "apt install libjudy-dev"')

# Logging goes through spdlog (which brings fmt); it is part of the public
# headers (config::log), so every user of the library needs it too.
spdlog_dep = dependency('spdlog', required : false)
if not spdlog_dep.found()
    error('spdlog required, please install e.g. "apt install libspdlog-dev"')
endif

# Glaze (JSON) and CLI11 (the mdp_peer command line) are header-only and never
# appear in the public headers. Glaze needs C++23.
assert(cxx.has_header('glaze/glaze.hpp'), 'Glaze required, please install e.g. the "glaze" package')
assert(cxx.has_header('CLI/CLI.hpp'), 'CLI11 required, please install e.g. "apt install libcli11-dev"')

external_deps = [thread_dep, spdlog_dep]#, judy_lib_dep, boost_dep, boost_po_dep]

inc = include_directories('include')

# Warnings are errors, tests and sources alike.
werror_args = ['-Werror']

# The warning set the sources of src/ (and the headers of include/ they compile) are held to. src_warnings_clean is
# the part the compiler reports nothing for: the gate builds with it, as errors (-Dsrc_warnings=gate).
# src_warnings_open still has findings: -Dsrc_warnings=review compiles with both parts and without -Werror for src/,
# for tools/review.py to count. A flag moves to the clean list when its last warning is gone. Third-party headers are
# system headers and stay quiet, except that g++ reports -Wnull-dereference inside Asio's after inlining.
src_warnings_clean = ['-Wall', '-Wextra', '-Wpedantic', '-Wnon-virtual-dtor', '-Woverloaded-virtual',
    '-Wdouble-promotion', '-Wformat=2']
src_warnings_open = ['-Wshadow', '-Wconversion', '-Wsign-conversion', '-Wold-style-cast']
if cxx.get_id() == 'clang'
    src_warnings_clean += ['-Wnull-dereference']
else
    src_warnings_open += ['-Wnull-dereference']
endif
src_args = werror_args
if get_option('src_warnings') == 'gate'
    src_args = werror_args + cxx.get_supported_arguments(src_warnings_clean)
elif get_option('src_warnings') == 'review'
    src_args = cxx.get_supported_arguments(src_warnings_clean + src_warnings_open)
endif

# Trace log lines are compiled in only with -Dmdp_trace=true: spdlog removes
# the call sites above SPDLOG_ACTIVE_LEVEL at compile time.
trace_args = ['-DSPDLOG_ACTIVE_LEVEL=SPDLOG_LEVEL_DEBUG']
if get_option('mdp_trace')
    trace_args = ['-DMDP_TRACE', '-DSPDLOG_ACTIVE_LEVEL=SPDLOG_LEVEL_TRACE']
endif

# Mutations are compiled in only with -Dmutations=true (tests/mutation); each is inside #ifdef MDP_MUTATIONS.
mutation_args = []
if get_option('mutations')
    mutation_args = ['-DMDP_MUTATIONS']
endif

# Programs that use the library (mdp_peer, examples) are compiled against a
# directory that holds nothing but copies of the public headers
# (build/include/mdp/*.h), to prove that they need nothing else.
subdir('include/mdp')
public_inc_args = ['-I' + meson.current_build_dir() / 'include']

subdir('src/mdp')
subdir('src/peer')
subdir('tools/bench')
subdir('examples')

subdir('tests')
