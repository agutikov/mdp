tests_inc = include_directories('.')

foreach t : ['smoke']
    exe = executable('test_' + t, 'test_' + t + '.cc',
        include_directories : [inc, tests_inc],
        cpp_args : werror_args,
        dependencies : external_deps)
    test(t, exe)
endforeach
