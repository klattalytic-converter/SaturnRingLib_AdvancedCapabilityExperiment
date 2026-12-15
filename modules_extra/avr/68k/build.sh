#!/bin/sh
# Rebuilds ../bin/avr_68k.bin from avr_68k.c with a freestanding 68000 toolchain.
# Ubuntu/Debian: apt-get install gcc-m68k-linux-gnu binutils-m68k-linux-gnu
# Other toolchains: M68K_PREFIX=m68k-elf ./build.sh
set -e
cd "$(dirname "$0")"
PREFIX="${M68K_PREFIX:-m68k-linux-gnu}"
OUT=../bin
TMP="${TMPDIR:-/tmp}/avr_68k.$$"
mkdir -p "$TMP" "$OUT"
trap 'rm -rf "$TMP"' EXIT

"$PREFIX-gcc" -m68000 -Os -Wall -Wextra -Wno-array-bounds -ffreestanding -nostdlib -fno-pie \
    -fomit-frame-pointer -fno-asynchronous-unwind-tables -I../INC -c -o "$TMP/avr_68k.o" avr_68k.c
"$PREFIX-ld" -T avr_68k.ld --build-id=none --no-warn-rwx-segments -o "$TMP/avr_68k.elf" "$TMP/avr_68k.o"
"$PREFIX-objcopy" -O binary "$TMP/avr_68k.elf" "$OUT/avr_68k.bin"
"$PREFIX-objdump" -d "$TMP/avr_68k.elf" > "$TMP/avr_68k.lst"
( cd "$OUT" && sha256sum avr_68k.bin > avr_68k.bin.sha256 )
echo "avr_68k.bin: $(wc -c < "$OUT/avr_68k.bin") bytes"
cat "$OUT/avr_68k.bin.sha256"
if [ -n "$AVR_68K_LISTING" ]; then cp "$TMP/avr_68k.lst" "$AVR_68K_LISTING"; fi
