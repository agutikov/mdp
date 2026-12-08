stream_sink = executable('stream_sink', 'stream_sink.cc',
    cpp_args : werror_args + public_inc_args,
    link_with : mdp_lib,
    dependencies : external_deps)
stream_source = executable('stream_source', 'stream_source.cc',
    cpp_args : werror_args + public_inc_args,
    link_with : mdp_lib,
    dependencies : external_deps)
test('stream_example', find_program('bash'), timeout : 120,
    args : [files('run_stream.sh'), stream_sink, stream_source])
