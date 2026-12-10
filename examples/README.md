# Examples

Programs written against the public headers only, one folder each. They are built with the library (option `examples`)
into `build/examples/<folder>/`, and each folder has a script that runs its programs against each other on loopback as a
test. Every program's `--help` says what it takes.

**How to read them.** Each example is split so that the MDP calls can be read without the rest: one file (or two) holds
the library's use, with comments that teach it; a `*_main.cc` holds only the command line, and the rest of the
folder's files are the application (`protocol.h`) or plain C++ the example needs (a mapped file, a ring of requests). The
code every example shares is in [common/](common/): [common/cli.h](common/cli.h) (the command line, one style in all, and the
options of all: `--log-level`, `--memory-limit`) and [common/run.h](common/run.h) (stopping on a signal, the line that says
where a program listens, the one place an exception ends a program). The command lines are parsed with
[CLI11](https://github.com/CLIUtils/CLI11) (`libcli11-dev`, Arch `cli11`), header-only; without it no example is built.
`--memory-limit` is the library's key of that name: a context takes and writes all of it when it starts (docs/memory.md).

| Folder | Shows | Calls | Test |
| --- | --- | --- | --- |
| [echo/](echo/) | the smallest server and client | `send()`, `receive()` (`mdp/context.h`) | `echo_example` |
| [stream/](stream/) | a stream of messages, written and read in the library's memory | `claim()`, `commit()`, `completed()`, `take()`, `release()` (`mdp/batch.h`) | `stream_example` |
| [chat/](chat/) | a terminal chat: a server, clients, private messages | `send()` to one and to many, `receive()`, `peer()`, `poll_events()` | `chat_example` |
| [filecopy/](filecopy/) | a file sent as messages of 1 MiB of several blocks: read into the claimed blocks, written from the views' blocks; the library copies nothing but the placement | `claim_message()`, `commit_message()`, `take()` | `filecopy_example` |
| [blockfile/](blockfile/) | 4 KiB reads and writes of a file mapped by a server, and the load that measures them; the server on the batch calls and on the single calls, to read side by side | batch calls; `send()`, `receive()` | `blockfile_example`, `blockfile_simple_example` |

## echo

```
build/examples/echo/echo_server 127.0.0.1 9000 1 &     # receives one message and answers it
build/examples/echo/echo_client 127.0.0.1 9000 1
```

Files: [echo/server.cc](echo/server.cc) and [echo/client.cc](echo/client.cc) are the MDP use (a context, `start()`, `connect()`,
`send()`, `receive()`); [echo/echo.h](echo/echo.h) is what the two offer to `main()`. The echo stays on the single calls: it
is one message at a time, so a batch has nothing to gather, and it is the shortest way to use the library.

## stream

```
build/examples/stream/stream_sink 127.0.0.1 9001 1000000 --check &     # takes views until it has the million
build/examples/stream/stream_source 127.0.0.1 9001 1000000 --check     # claim, commit, completed
```

Files: [stream/source.cc](stream/source.cc) and [stream/sink.cc](stream/sink.cc) are the MDP use; [stream/payload.h](stream/payload.h)
is what a message holds with `--check`. Message n begins with n; the sink checks that each number arrives once. With `--check`
the source fills every word of every message with a value that follows from n, and the sink verifies each word it receives; the
test runs a source that does not, against a sink that checks, and requires the sink to say so. A message is one datagram
(`block_size`); a larger one is the `filecopy` example.

## chat

```
build/examples/chat/chat_server 127.0.0.1 9000
build/examples/chat/chat_client 127.0.0.1 9000 alice   # one terminal each
build/examples/chat/chat_client 127.0.0.1 9000 bob
```

A line typed is said to the room; `/msg NAME TEXT` says it to one, `/who` lists who is there, `/quit` or Ctrl-C leaves.
Everything is in memory: the server knows who is in the room and keeps no history. A client or server silent for 3 s is
taken as gone; a client joins a restarted server again by itself. Lines appear in the order they arrive, so a lost and
resent datagram can change their order.

The client draws its screen with [FTXUI](https://github.com/ArthurSonzogni/FTXUI) (`libftxui-dev`, Arch `ftxui`);
without it only the server is built. `--plain` reads lines from standard input and writes to standard output instead.

Files: [chat/server.cc](chat/server.cc) is the room and its MDP calls; [chat/session.h](chat/session.h) is the client's
(a context, the server's peer, what typed lines and received messages mean); [chat/ui.h](chat/ui.h) with
[chat/plain.cc](chat/plain.cc) and [chat/screen.cc](chat/screen.cc) is the terminal, which only draws what the session shows.

The messages, one MDP message of text each ([chat/protocol.h](chat/protocol.h)):

| Client to server | Server to clients |
| --- | --- |
| `join NAME` | to the new one `welcome NAME...` or `refused REASON`; to the others `joined NAME` |
| `say TEXT` | to everyone `said NAME TEXT` |
| `msg NAME TEXT` | to that one `private SENDER TEXT`, or to the sender `error no such user: NAME` |
| `who` | `who NAME...` |
| `leave` | to the others `left NAME` |

## blockfile

```
build/examples/blockfile/blockfile_server 127.0.0.1 9100 /dev/shm/blocks --size 64M
build/examples/blockfile/blockfile_client 127.0.0.1 9100 --connections 4 --depth 128 --read-percent 70 --seconds 10 --check
```

A deliberately limited application, and a small benchmark of the library under it:

- One server maps one file and serves one client: the first address that asks owns the file, any number of its ports
  are connections of it, and it is free again when all of them have been silent (`--release-after`, 3 s).
- Only whole blocks of 4 KiB are read and written, each request and each reply in one datagram.
- There is no ordering and no read guarantee: requests are served as they arrive, so a read can return what a later
  write put there or miss an earlier one.
- Writes are confirmed in batches: one message names the writes done since the last batch of requests was taken (at
  most 512). Confirmed means copied into the mapping, not written to a drive.

Both ends use 8 KiB blocks, because 4 KiB of data and a header do not fit a 4 KiB one. The library checks the path
against the block size, so the MTU must be at least 8240 bytes although the largest datagram sent here is 4160 on the
wire: loopback (65536) and jumbo frames do, a 1500-byte Ethernet does not, and both programs say so.

The messages ([blockfile/protocol.h](blockfile/protocol.h)); every one starts with `u8 type, u8 status, u16 count,
u32 zero, u64 arg`, little-endian:

| Type | Direction | `arg` | Follows the header | Bytes |
| --- | --- | --- | --- | --- |
| `info` | to the server | 0 | | 16 |
| `info_reply` | to the client | blocks of the file | | 16 |
| `read` | to the server | block | | 16 |
| `write` | to the server | block | the 4096 bytes | 4112 |
| `read_data` | to the client | message id of the `read` | the 4096 bytes, unless `status` is not ok | 4112 or 16 |
| `written` | to the client | 0 | `count` message ids of `write`s | 16 + 8 · `count` |

`status` is `ok`, `out_of_range` or `not_owner`. A request needs no id of its own: the library gives every message to a
peer one, the receiver sees it, and the reply names it.

The client keeps `--depth` requests outstanding on each of `--connections` contexts, and prints the operations per
second, the data rate and the latency of reads and of writes (the upper bound of the bin of the library's histogram
layout that holds the percentile: at most 12.5 % above it), how many writes a confirmation named, and what failed.
`--ops N` runs that many operations per connection instead of a duration. `--check` verifies that every block read holds
what the client writes to that block number, or zeros. A file on `tmpfs` (`/dev/shm`) measures the protocol and the
copies; on a drive the numbers are those of the page cache, since nothing is synced.

Files: [blockfile/server.cc](blockfile/server.cc), the server's MDP use on the batch calls (`mdp/batch.h`,
[stream/](stream/)); [blockfile/server_simple.cc](blockfile/server_simple.cc), the same server on `receive()` and `send()`, to be
read beside it (`blockfile_server_simple`; the same protocol, the same command line, so either serves the client);
[blockfile/client.cc](blockfile/client.cc), the client's, on the batch calls. The rest is the application and plain C++:
[blockfile/protocol.h](blockfile/protocol.h), [blockfile/owner.h](blockfile/owner.h) (who may use the file),
[blockfile/mapped_file.h](blockfile/mapped_file.h), [blockfile/outstanding.h](blockfile/outstanding.h) (the requests sent and
not answered), [blockfile/latencies.h](blockfile/latencies.h), [blockfile/pattern.h](blockfile/pattern.h) (what `--check` expects);
`server_main.cc` and `client_main.cc` are the command lines, the client's threads and report.

- The batch server takes views of the requests, copies a written block from the view into the mapping and a block to read from
  the mapping into the slot its reply is sent from: one copy each, and no message is allocated or copied by the library
  for the application. A connection of the owner has a `batch_sender` of its own; the replies of a batch of requests are
  committed in groups, so that the library sends the first while the next are written. The refusals, which need no
  connection of the owner, go by `send()`.
- The simple server gets each request in a buffer `receive()` allocates, and `send()` copies each reply out of a buffer of
  its own: the same work with the library's copies and an allocation a message more.
- The client writes each request into a slot (a write's block is filled in the slot), commits the batch, and reads the
  replies as views, checking a block where it lies. The requests wait in a ring indexed by the id the library gave them,
  the latencies are counted in bins: nothing is allocated for an operation once the contexts have their slots.
- The mapped file is the application's memory, and it is not lent to the library: a block is copied between the mapping and
  the library's slots or views, because the library sends from and receives into the memory it took when the context started.

One server context is one engine thread, and the default load (4 connections of 128) is enough to keep it busy: more
outstanding requests make the replies wait longer, not come faster. A load far below that leaves the server idle between
requests, and what is measured is the round trip. A client with more connections than CPUs to run them on is slower.

## filecopy

```
build/examples/filecopy/file_sink 127.0.0.1 9200 /tmp/out 52428837 &    # writes each view's blocks with one pwritev
build/examples/filecopy/file_source 127.0.0.1 9200 /tmp/in               # claim_message, preadv into its blocks, commit_message
```

Files: [filecopy/source.cc](filecopy/source.cc) and [filecopy/sink.cc](filecopy/sink.cc) are the MDP use;
[filecopy/filecopy.h](filecopy/filecopy.h) says what the two offer and what message n holds.

Message n (counting from 1) holds the bytes from (n - 1) MiB of the file on, so the sink writes it where its number says. The
test copies a file of 50 MiB on a tmpfs and compares it; no drive is read or written. Of the library's copies only the
placement of each received datagram into a block is made (`stats.copies`: the statistics page).
