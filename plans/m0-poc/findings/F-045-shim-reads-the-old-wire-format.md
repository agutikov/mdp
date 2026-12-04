# F-045 — `tools/udp_shim.py` reads the original wire format in its trace and in `--strip-confirm-ids`: the library's datagrams are in network byte order

**Kind:** limitation (benchmark tool). **Status:** confirmed (`tools/witnesses/F-045`), open: found by P4-S7 while building the hold of one request; the hold reads the current format (`parse_current`), the trace and the strip option are unchanged (a witness for the original, F-001, uses them).

`parse_mdp` unpacks the 20-byte header as little-endian (`<QIII`, the original's host order); the library's header is in network byte order (`src/mdp/wire.h`). A data datagram of message id 7 is read as id 0, and a confirmation (service flag in the top bit of the first byte)
as a data datagram. A trace of the current library through the shim is therefore wrong, and `--strip-confirm-ids` would not find an entry; nothing in the benchmark tree uses them with the library.

```
$ tools/witnesses/F-045/run.sh
data datagram of id 7: parse_mdp says data id 0, parse_current says data id 7
confirmation: parse_mdp says data, parse_current says service
```

**Not done.** Teaching the trace and the strip option the current format (a confirmation now carries the sender's watermark and incarnation words before its entries) is a change of the tool that no row needs; parked.
