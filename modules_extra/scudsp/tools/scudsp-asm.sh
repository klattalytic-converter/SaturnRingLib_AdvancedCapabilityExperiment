#!/bin/sh
# Assembles an SCU-DSP program with scu-dsp-asm (builds it on first use; needs a host g++ with C++20).
#   scudsp-asm.sh [-s] input.asm output
# Without -s the output is raw big-endian words. With -s it is one "0xXXXXXXXX, // disassembly" line per word.
# The build goes to $SCUDSP_ASM_CACHE (default ${TMPDIR:-/tmp}/scudsp-asm), never into the source tree.
set -eu
src="$(cd "$(dirname "$0")" && pwd)/scu-dsp-asm"
cache="${SCUDSP_ASM_CACHE:-${TMPDIR:-/tmp}/scudsp-asm}"
mkdir -p "$cache"
cp -ru "$src/." "$cache/"
make -s -C "$cache" CXX="${SCUDSP_HOST_CXX:-g++}" scu-dsp-asm >&2
exec "$cache/scu-dsp-asm" "$@"
