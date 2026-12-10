stream_sink = executable('stream_sink', ['sink.cc', 'sink_main.cc'],
    cpp_args : werror_args + public_inc_args,
    include_directories : example_common_inc,
    link_with : mdp_lib,
    dependencies : example_deps)
stream_source = executable('stream_source', ['source.cc', 'source_main.cc'],
    cpp_args : werror_args + public_inc_args,
    include_directories : example_common_inc,
    link_with : mdp_lib,
    dependencies : example_deps)
test('stream_example', find_program('bash'), timeout : 120,
    args : [files('run_stream.sh'), stream_sink, stream_source])
