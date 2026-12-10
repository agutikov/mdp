file_sink = executable('file_sink', ['sink.cc', 'sink_main.cc'],
    cpp_args : werror_args + public_inc_args,
    include_directories : example_common_inc,
    link_with : mdp_lib,
    dependencies : example_deps)
file_source = executable('file_source', ['source.cc', 'source_main.cc'],
    cpp_args : werror_args + public_inc_args,
    include_directories : example_common_inc,
    link_with : mdp_lib,
    dependencies : example_deps)
test('filecopy_example', find_program('bash'), timeout : 120,
    args : [files('run_filecopy.sh'), file_sink, file_source])
