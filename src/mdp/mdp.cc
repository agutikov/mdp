#include "mdp.h"

#include "net.h"
#include "peer.h"
#include "receiver.h"
#include "sender.h"

#include <cstdio>
#include <thread>

asio::io_context io_context;

udp::socket sock(io_context);

std::string to_string(const mdp_endpoint_t& ep)
{
    return ep.address().to_string() + ":" + std::to_string(ep.port());
}

std::thread receiver_thread;
std::thread sender_thread;

void mdp_start_receiver(const mdp_endpoint_t& ep)
{
    int buf_size = 16 * 1024 * 1024;

    rstate.listen_addr = ep;

    // Bind receiver

    fprintf(stderr,
            "[*] Starting udpreceiver on %s, send/recv buffer %iKiB\n",
            to_string(rstate.listen_addr).c_str(),
            buf_size / 1024);

    sock.open(rstate.listen_addr.protocol());

    // sock.set_option(udp::socket::reuse_address(true));

    sock.bind(rstate.listen_addr);

    sock.set_option(udp::socket::receive_buffer_size(buf_size));
    sock.set_option(udp::socket::send_buffer_size(buf_size));

    // Start receiver thread

    fprintf(stderr, "[*] Starting receiver thread\n");

    receiver_thread = std::thread(receiver_thread_loop);
}

void mdp_start_sender(const mdp_endpoint_t& ep)
{
    sstate.gen_load = true;

    sstate.target_addr = ep;

    mdp_start_sender();
}

void mdp_start_sender()
{
    // Start sender thread

    fprintf(stderr, "[*] Starting sender thread\n");
    sender_thread = std::thread(sender_thread_loop);
}

void mdp_print_state()
{
    sstate.stats.print("send", ";  ");
    rstate.stats.print("rcvd", ";  ");
    rstate.data_stats.print("data", "\n");
    dump_peers();
    printf("\n");
}
