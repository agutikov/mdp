# The examples use the public headers only (see the top-level meson.build).
echo_server = executable('echo_server', 'echo_server.cc',
    cpp_args : werror_args + public_inc_args,
    link_with : mdp_lib,
    dependencies : external_deps)
echo_client = executable('echo_client', 'echo_client.cc',
    cpp_args : werror_args + public_inc_args,
    link_with : mdp_lib,
    dependencies : external_deps)
test('examples', find_program('bash'), timeout : 60,
    args : [files('run_echo.sh'), echo_server, echo_client])
