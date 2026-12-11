project('mdp', ['c', 'cpp'],
    version: '0.0.1',
    license: 'LGPL-3.0-or-later',
    meson_version: '>=0.63',
    default_options: ['cpp_std=c++23', 'buildtype=release'])


thread_dep = dependency('threads')

cxx = meson.get_compiler('cpp')

# Logging goes through spdlog (which brings fmt); it is part of the public
# headers (config::log), so every user of the library needs it too.
spdlog_dep = dependency('spdlog', required : false)
if not spdlog_dep.found()
    error('spdlog required, please install e.g. "apt install libspdlog-dev"')
endif

# Glaze (JSON) is header-only and never appears in the public headers. It needs C++23.
assert(cxx.has_header('glaze/glaze.hpp'), 'Glaze required, please install e.g. the "glaze" package')

external_deps = [thread_dep, spdlog_dep]

inc = include_directories('include')

# Warnings are errors, tests and sources alike.
werror_args = ['-Werror']

# The warning set the sources of src/ (and the headers of include/ they compile) are held to. src_warnings_clean is
# the part the compiler reports nothing for: -Dsrc_warnings=gate builds with it, as errors.
# src_warnings_open is what that leaves out: -Dsrc_warnings=review compiles with both parts and without -Werror
# for src/, so that the findings can be counted. Third-party headers are system headers and stay quiet, except that g++
# reports -Wnull-dereference inside third-party code after inlining, so with g++ that flag is left out.
src_warnings_clean = ['-Wall', '-Wextra', '-Wpedantic', '-Wnon-virtual-dtor', '-Woverloaded-virtual',
    '-Wdouble-promotion', '-Wformat=2', '-Wshadow', '-Wconversion', '-Wsign-conversion', '-Wold-style-cast']
src_warnings_open = []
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

# Which form of the sender window's records a context uses (src/mdp/pending_store.h). Both are compiled into every
# build; the definition names the one, for the library and for the tests that include its headers.
if get_option('sender_window') == 'ring'
    add_project_arguments('-DMDP_SENDER_WINDOW_RING', language : 'cpp')
endif

# The library's own functions are called directly and may be inlined in the unit that defines them: nobody is meant to
# interpose one of them (a program that replaces one of the C library's, as an allocation counter does, is not affected).
add_project_arguments(cxx.get_supported_arguments('-fno-semantic-interposition'), language : 'cpp')

# Trace log lines are compiled in only with -Dmdp_trace=true: spdlog removes
# the call sites above SPDLOG_ACTIVE_LEVEL at compile time.
trace_args = ['-DSPDLOG_ACTIVE_LEVEL=SPDLOG_LEVEL_DEBUG']
if get_option('mdp_trace')
    trace_args = ['-DMDP_TRACE', '-DSPDLOG_ACTIVE_LEVEL=SPDLOG_LEVEL_TRACE']
endif

# Mutations (deliberate defects, for testing test tools) are compiled in only with -Dmutations=true; each is
# inside #ifdef MDP_MUTATIONS.
mutation_args = []
if get_option('mutations')
    mutation_args = ['-DMDP_MUTATIONS']
endif

# Programs that use the library (the examples) are compiled against a
# directory that holds nothing but copies of the public headers
# (build/include/mdp/*.h), to prove that they need nothing else.
subdir('include/mdp')
public_inc_args = ['-I' + meson.current_build_dir() / 'include']

subdir('src/mdp')

if get_option('examples')
    subdir('examples')
endif

if get_option('tests')
    subdir('tests')
endif
