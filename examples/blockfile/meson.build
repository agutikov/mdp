# The server twice: the batch calls (server.cc) and receive() and send() (server_simple.cc), the same protocol and the same
# command line (server_main.cc), so that either serves the client.
blockfile_server = executable('blockfile_server', ['server.cc', 'server_main.cc'],
    cpp_args : werror_args + public_inc_args,
    include_directories : example_common_inc,
    link_with : mdp_lib,
    dependencies : example_deps)
blockfile_server_simple = executable('blockfile_server_simple', ['server_simple.cc', 'server_main.cc'],
    cpp_args : werror_args + public_inc_args,
    include_directories : example_common_inc,
    link_with : mdp_lib,
    dependencies : example_deps)
blockfile_client = executable('blockfile_client', ['client.cc', 'client_main.cc'],
    cpp_args : werror_args + public_inc_args,
    include_directories : example_common_inc,
    link_with : mdp_lib,
    dependencies : example_deps)
test('blockfile_example', find_program('bash'), timeout : 300,
    args : [files('run_blockfile.sh'), blockfile_server, blockfile_client])
test('blockfile_simple_example', find_program('bash'), timeout : 300,
    args : [files('run_blockfile.sh'), blockfile_server_simple, blockfile_client])
