#!/bin/sh
# Checks a sound RAM map (CUSTOM.MAP) against an upper limit, for the make-time check in the avr module.
#   check_map.sh MAP LIMIT      LIMIT is a number (0x5E000 or decimal), usually AVR_WINDOW_BASE
# Prints one line: "ok", "missing" (no such file) or "over <end of the highest entry> <limit>". Always exits 0 so make can
# read the line with $(shell).
map=$1
limit=$(( $2 ))
[ -f "$map" ] || { echo missing; exit 0; }
worst=0
# Entries are 8 bytes: command, start (3 bytes), flags, size (3 bytes); the list ends at 0xFFFF.
set -- $(od -An -v -tu1 "$map")
while [ $# -ge 8 ]; do
    [ "$1" = 255 ] && [ "$2" = 255 ] && break
    start=$(( $2 * 65536 + $3 * 256 + $4 ))
    size=$(( $6 * 65536 + $7 * 256 + $8 ))
    end=$(( start + size ))
    [ $end -gt $worst ] && worst=$end
    shift 8
done
if [ $worst -gt $limit ]; then echo "over $worst $limit"; else echo ok; fi
