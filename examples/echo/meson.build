echo_server = executable('echo_server', ['server.cc', 'server_main.cc'],
    cpp_args : werror_args + public_inc_args,
    include_directories : example_common_inc,
    link_with : mdp_lib,
    dependencies : example_deps)
echo_client = executable('echo_client', ['client.cc', 'client_main.cc'],
    cpp_args : werror_args + public_inc_args,
    include_directories : example_common_inc,
    link_with : mdp_lib,
    dependencies : example_deps)
test('echo_example', find_program('bash'), timeout : 60,
    args : [files('run_echo.sh'), echo_server, echo_client])
