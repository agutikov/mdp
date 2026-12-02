#!/usr/bin/env bash
# Fails if raw bytes are held in a std::vector (use mdp::buffer, or a span for
# a view): vector<std::byte>, <uint8_t>, <unsigned char>, <char>, <int8_t>.
# Typed element lists (ids, structs) stay vectors. No exceptions are allowed;
# if one is ever needed, list the file and the reason here and filter it below.
set -euo pipefail
cd "$(dirname "$0")/.."
bad=$(grep -rnE 'vector\s*<\s*((std::)?(byte|uint8_t|int8_t)|(unsigned|signed)?\s*char|std::byte)\s*[,>]' \
      include src tests examples --include='*.cc' --include='*.h' --include='*.hpp' --include='*.cpp' || true)
if [ -n "$bad" ]; then
    echo "$bad"
    echo "check_no_byte_vectors: FAIL: raw bytes belong in mdp::buffer / std::span, not std::vector" >&2
    exit 1
fi
echo "check_no_byte_vectors: ok"
