#!/bin/sh
# Runs srldspc, building it on first use (needs a host g++ with C++20 and gcc).
#   srldspc.sh check|build|disasm|run ...
# The build goes to $SRLDSPC_CACHE (default ${TMPDIR:-/tmp}/srldspc), never into the source tree.
set -eu
here="$(cd "$(dirname "$0")" && pwd)"
cache="${SRLDSPC_CACHE:-${TMPDIR:-/tmp}/srldspc}"
mkdir -p "$cache"
make -s -C "$here" OUT="$cache" CXX="${SRLDSPC_HOST_CXX:-g++}" CC="${SRLDSPC_HOST_CC:-gcc}" "$cache/srldspc" >&2
exec "$cache/srldspc" "$@"
