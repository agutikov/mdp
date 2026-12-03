#!/usr/bin/env bash
# F-033 witness (against the current tree): a one-way run of the library with 1 MiB messages, `max_message_size` 2 MiB (so the
# reassembly bound `max_reassembly_bytes` 0 is four times that, 8 MiB), in 4 KiB blocks and in 8 KiB blocks, one repeat of 20 s
# after a warm-up of 4 s each, taken by the runner from a sweep file written here (the committed `blocksize_bulk` pins 7 MiB).
# With 4 KiB blocks the receiver holds more messages half received than its bound lets it, drops the blocks of new messages
# unconfirmed (`blocks_dropped_limit`, read in the responder's summary, which a run that does not end leaves unwritten), and the sender
# sends most blocks again: goodput falls to a hundredth of the 8 KiB point's.
# The counts depend on the host; the lines printed do not. Takes about two minutes.
set -euo pipefail
root=$(cd "$(dirname "$0")/../../.." && pwd)
d=$(mktemp -d /tmp/f033.XXXXXX)
trap 'rm -rf "$d"' EXIT
sed -e 's/^max_message_size = .*/max_message_size = "2MiB"/' -e 's/^name = .*/name = "f033"/' -e 's/^values = .*/values = ["4KiB", "8KiB"]/' \
    "$root/tools/bench/sweeps/blocksize_bulk.toml" > "$d/f033.toml"
python3 "$root/tools/bench/run.py" "$d/f033.toml" --runs-dir "$d/runs" --only repeat=1 >/dev/null 2>&1 || true
python3 -I - "$d/runs" <<'P'
import glob, json, sys
rows = {}
for f in sorted(glob.glob(sys.argv[1] + "/f033/*/req.json")):
    q = json.load(open(f))
    block = int([x for x in q["library_config"].split(";") if x.startswith("block_size=")][0].split("=")[1])
    rows[block] = (q["msgs_per_s"], q["retransmitted_bytes_share"])
if sorted(rows) != [4096, 8192]:
    sys.exit("points found: %s" % sorted(rows))
for block in (4096, 8192):
    print("%d KiB blocks: sent more than half of the bytes again: %s" % (block // 1024, "yes" if rows[block][1] > 0.5 else "no"))
print("goodput of the 4 KiB point below a tenth of the 8 KiB point: %s" % ("yes" if rows[4096][0] < rows[8192][0] / 10 else "no"))
P
