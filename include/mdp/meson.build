# The public headers, installed as <prefix>/include/mdp/*.h, and copies of them in the build tree
# (build/include/mdp/*.h).
public_headers = ['batch.h', 'buffer.h', 'config.h', 'context.h', 'filter.h', 'histogram.h', 'messages.h', 'stats.h']
install_headers(public_headers, subdir : 'mdp')
foreach h : public_headers
    configure_file(input : h, output : h, copy : true)
endforeach
