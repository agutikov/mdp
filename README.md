# MDP — Message Delivery Protocol

A message-oriented transport over UDP for communication between components of
distributed systems. The unit of transfer is a message, not a byte stream.

This page describes what the code does today.

## What exists

- A C++20 library (`src/mdp/`, header `include/mdp.h`) with one receiver
  thread (`recvmmsg`) and one sender thread (`sendmmsg`) per process.
- Peers are identified by UDP address and created on the first packet from
  them.
- Each message carries a 64-bit id with flags (service, delivered, multipart,
  cancelled) in the top byte, a size, a block sequence number and a CRC field.
- Receiving peers batch confirmations; confirmations are retransmitted with
  exponential back-off until the sender's watermark
  (`complete_confirmed_msg_id`) passes them.
- `mdp_peer` (`src/peer/`) is a demo executable. With a peer address it
  generates load; without one it only receives. It prints packet and byte rates
  and per-peer watermarks once a second.

## What does not work yet

- Data messages are not retransmitted and are not queued for the application.
- Messages larger than one packet are not supported.
- The CRC field is not computed or checked; header fields are host-endian.
- State is process-global: one socket, one set of threads per process.

## Build and run

Requires Meson, Ninja, a C++20 compiler and the Asio headers
(e.g. `apt install libasio-dev`).

```
meson setup build
ninja -C build
build/src/peer/mdp_peer 127.0.0.1 9000                    # receiver
build/src/peer/mdp_peer 127.0.0.1 9001 127.0.0.1 9000     # sender to it
```

## Protocol notes

`peer.txt` holds the original design notes for the confirmation scheme.

## License

See `LICENSE`.
