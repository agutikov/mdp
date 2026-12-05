blockfile_server = executable('blockfile_server', 'server.cc',
    cpp_args : werror_args + public_inc_args,
    link_with : mdp_lib,
    dependencies : external_deps)
blockfile_client = executable('blockfile_client', 'client.cc',
    cpp_args : werror_args + public_inc_args,
    link_with : mdp_lib,
    dependencies : external_deps)
test('blockfile_example', find_program('bash'), timeout : 300,
    args : [files('run_blockfile.sh'), blockfile_server, blockfile_client])
