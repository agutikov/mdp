#!/bin/sh
# Builds and runs the buffer-layout probes (evidence for the buffer-layout design
# note; not part of the library or the gate).
#   probe_odirect DIR: pwritev(O_DIRECT) iovec layouts on the device holding DIR
#   (default build/probe_buffer_layout, i.e. the device of this checkout).
#   probe_udp_offload: UDP_SEGMENT/UDP_GRO scatter into header/payload iovecs,
#   a rough rate against sendmmsg/recvmmsg, MSG_ZEROCOPY on loopback.
# usage: tools/probe_buffer_layout/run.sh [DIR]     (output also in the build dir)
set -eu
root=$(cd "$(dirname "$0")/../.." && pwd)
out=${PROBE_OUT:-$root/build/probe_buffer_layout}
mkdir -p "$out"
dir=${1:-$out}
${CXX:-c++} -std=c++23 -O2 -Wall -Wextra "$root/tools/probe_buffer_layout/probe_odirect.cc" -o "$out/probe_odirect"
${CXX:-c++} -std=c++23 -O2 -Wall -Wextra -pthread "$root/tools/probe_buffer_layout/probe_udp_offload.cc" -o "$out/probe_udp_offload"
{
    echo "kernel $(uname -r); governor $(cat /sys/devices/system/cpu/cpu0/cpufreq/scaling_governor 2>/dev/null || echo ?); epp $(cat /sys/devices/system/cpu/cpu0/cpufreq/energy_performance_preference 2>/dev/null || echo ?)"
    echo
    "$out/probe_odirect" "$dir" 2000
    echo
    "$out/probe_udp_offload" 400000
} | tee "$out/result.txt"
