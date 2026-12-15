#!/bin/sh
# Rebuilds ../data/SDRV.BIN from main.c with a freestanding 68000 toolchain.
# Ubuntu/Debian: apt-get install gcc-m68k-linux-gnu binutils-m68k-linux-gnu
# Other toolchains: M68K_PREFIX=m68k-elf ./build.sh
# OUT=<dir> writes the binary somewhere else (used to compare builds).
set -e
cd "$(dirname "$0")"
PREFIX="${M68K_PREFIX:-m68k-linux-gnu}"
OUT="${OUT:-../data}"
TMP="${TMPDIR:-/tmp}/calypone_68k.$$"
mkdir -p "$TMP" "$OUT"
trap 'rm -rf "$TMP"' EXIT

# Flags from upstream PROJ/makefile, plus what a Linux-targeted gcc needs to emit a flat binary.
"$PREFIX-gcc" -O2 -std=gnu99 -Wall -Wno-char-subscripts -mc68000 -mno-align-int -mno-strict-align \
    -ffreestanding -nostdlib -nodefaultlibs -fno-pie -no-pie -fno-asynchronous-unwind-tables \
    -Wl,--build-id=none -Wl,--no-warn-rwx-segments -Wl,-Map,"$TMP/sdrv.map" -T linker -o "$TMP/sdrv.elf" main.c
"$PREFIX-objcopy" -O binary "$TMP/sdrv.elf" "$OUT/SDRV.BIN"
"$PREFIX-nm" -n "$TMP/sdrv.elf" > "$TMP/sdrv.sym"
( cd "$OUT" && sha256sum SDRV.BIN ) > SDRV.BIN.sha256
echo "SDRV.BIN: $(wc -c < "$OUT/SDRV.BIN") bytes, end of .bss: $(grep -i ' _end$\| end$' "$TMP/sdrv.sym" | head -1)"
cat SDRV.BIN.sha256
if [ -n "$CALYPONE_68K_SYMBOLS" ]; then cp "$TMP/sdrv.sym" "$CALYPONE_68K_SYMBOLS"; fi
