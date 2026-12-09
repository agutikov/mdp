file_sink = executable('file_sink', 'file_sink.cc',
    cpp_args : werror_args + public_inc_args,
    link_with : mdp_lib,
    dependencies : external_deps)
file_source = executable('file_source', 'file_source.cc',
    cpp_args : werror_args + public_inc_args,
    link_with : mdp_lib,
    dependencies : external_deps)
test('filecopy_example', find_program('bash'), timeout : 120,
    args : [files('run_filecopy.sh'), file_sink, file_source])
