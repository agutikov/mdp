#!/usr/bin/env bash
# F-045 witness (against the current tree): tools/udp_shim.py reads the original wire format (little-endian) in its trace and in
# --strip-confirm-ids; the library's is in network byte order (src/mdp/wire.h). A data datagram of message id 7 and a confirmation are
# read wrongly by parse_mdp and rightly by parse_current (the hold's reader). Nothing is sent.
set -uo pipefail
root=$(cd "$(dirname "$0")/../../.." && pwd)
python3 -I - "$root" <<'P'
import struct, sys
sys.path.insert(0, sys.argv[1] + "/tools")
import udp_shim
data = struct.pack(">QIII", 7, 4096, 0, 0) + bytes(4096)
conf = struct.pack(">QIII", (0x81 << 56) | 9, 16, 0, 0) + bytes(16)
print("data datagram of id 7: parse_mdp says %s id %d, parse_current says %s id %d" % (
    udp_shim.parse_mdp(data)["kind"], udp_shim.parse_mdp(data)["id"], udp_shim.parse_current(data)["kind"], udp_shim.parse_current(data)["id"]))
print("confirmation: parse_mdp says %s, parse_current says %s" % (udp_shim.parse_mdp(conf)["kind"], udp_shim.parse_current(conf)["kind"]))
P
