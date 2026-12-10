chat_server = executable('chat_server', ['server.cc', 'server_main.cc'],
    cpp_args : werror_args + public_inc_args,
    include_directories : example_common_inc,
    link_with : mdp_lib,
    dependencies : example_deps)

# The client draws its screen with FTXUI; without it only the server is built.
ftxui_dep = dependency('ftxui', required : false, include_type : 'system')
if ftxui_dep.found()
    chat_client = executable('chat_client', ['plain.cc', 'screen.cc', 'client_main.cc'],
        cpp_args : werror_args + public_inc_args,
        include_directories : example_common_inc,
        link_with : mdp_lib,
        dependencies : example_deps + [ftxui_dep])
    test('chat_example', find_program('bash'), timeout : 120,
        args : [files('run_chat.sh'), chat_server, chat_client])
else
    message('FTXUI not found: the chat client and the test chat_example are left out')
endif
