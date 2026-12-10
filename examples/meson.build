# One folder per example. The examples use the public headers only (see the top-level meson.build) and the command lines
# of CLI11, which only the examples need: without it none of them is built.
cli11_dep = dependency('CLI11', required : false)
if not cli11_dep.found() and cxx.has_header('CLI/CLI.hpp')
    cli11_dep = declare_dependency() # header-only, in a place the compiler looks in
endif
if cli11_dep.found()
    # The boilerplate every example shares (the command line, signals): common/.
    example_common_inc = include_directories('common')
    example_deps = external_deps + [cli11_dep]
    subdir('echo')
    subdir('stream')
    subdir('chat')
    subdir('blockfile')
    subdir('filecopy')
else
    message('CLI11 not found: the examples and their tests are left out (apt install libcli11-dev)')
endif
