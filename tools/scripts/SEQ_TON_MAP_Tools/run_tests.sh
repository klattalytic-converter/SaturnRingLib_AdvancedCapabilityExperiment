#!/bin/sh
# Tests for the SEQ/TON tools. Needs python3. Run from anywhere.
set -eu
here="$(cd "$(dirname "$0")" && pwd)"
work="${TMPDIR:-/tmp}/seqton-tests.$$"
mkdir -p "$work/in"
trap 'rm -rf "$work"' EXIT
fails=0
fail() { echo "FAIL: $*"; fails=$((fails + 1)); }
ok() { echo "ok:   $*"; }

# 1. Map generator: file sizes of the music in Frogbull's sample (largest SEQ 41043 bytes, largest TON 247350 bytes)
#    must give the entries of the CUSTOM.MAP shipped with that sample (its 8-byte 0xFF tail is shortened to 2 here).
python3 -I - "$work/in" <<'PY'
import sys
d = sys.argv[1]
for name, size in (("A.SEQ", 5833), ("B.SEQ", 41043), ("C.SEQ", 7515), ("A.TON", 194730), ("B.TON", 247350), ("C.TON", 65720)):
    open(f"{d}/{name}", "wb").write(bytes(size))
PY
python3 -I "$here/saturn_map_generator.py" "$work/in" "$work/CUSTOM.MAP" > "$work/gen.out"
want="3000c0008001004020 01c0408000054010 0245808000016e00 0246ee800088ec11 02cfdc8000a06001 0370408003c640ffff"
want=$(echo "$want" | tr -d ' ')
got=$(od -An -tx1 -v "$work/CUSTOM.MAP" | tr -d ' \n')
# the spaces in $want only split the literal; compare as one string
[ "$got" = "$want" ] && ok "map generator: entries equal Frogbull's CUSTOM.MAP" || fail "map: got $got want $want"
grep -q "TON1 start: 0x037040" "$work/gen.out" && ok "map generator: TON bank 1 starts at 0x037040" || fail "map generator output"

# no files, no map
mkdir "$work/empty"
python3 -I "$here/saturn_map_generator.py" "$work/empty" "$work/none.MAP" > /dev/null 2>&1 && fail "empty folder was accepted" || ok "map generator: refuses a folder without SEQ files"

# 2. MIDI converter: a format-0 file converts, format 1 is refused.
python3 -I - "$work" <<'PY'
import sys
w = sys.argv[1]
def vlq(n):
    out = [n & 0x7F]
    n >>= 7
    while n:
        out.append(0x80 | (n & 0x7F))
        n >>= 7
    return bytes(reversed(out))
def midi(fmt):
    tr = bytearray()
    tr += b"\x00\xFF\x51\x03\x07\xA1\x20"                 # 120 bpm
    tr += b"\x00\xC0\x05"                                  # program change
    tr += b"\x00\x90\x3C\x64" + vlq(96) + b"\x80\x3C\x40"  # one quarter note
    tr += vlq(0) + b"\x90\x40\x64" + vlq(96) + b"\x80\x40\x40"
    tr += b"\x00\xFF\x2F\x00"
    return b"MThd\x00\x00\x00\x06" + fmt.to_bytes(2, "big") + b"\x00\x01\x00\x60" + b"MTrk" + len(tr).to_bytes(4, "big") + bytes(tr)
open(w + "/f0.mid", "wb").write(midi(0))
open(w + "/f1.mid", "wb").write(midi(1))
PY
python3 -I "$here/saturn_mid2seq.py" "$work/f0.mid" "$work/T.SEQ" > /dev/null && ok "mid2seq converts a format-0 file" || fail "mid2seq on format 0"
python3 -I - "$work/T.SEQ" <<'PY' && ok "SEQ header: 1 song, resolution 96, 2 tempo events, data after them" || fail "SEQ header"
import sys
b = open(sys.argv[1], "rb").read()
u16 = lambda o: (b[o] << 8) | b[o + 1]
u32 = lambda o: (u16(o) << 16) | u16(o + 2)
assert u16(0) == 1 and u32(2) == 6, "bank header"
assert u16(6) == 96 and u16(8) == 2 and u16(10) == 8 + 2 * 8 and u16(12) == 16, "SEQ header"
assert u32(14) == 0 and u32(18) == 500000, "first tempo event"
assert len(b) > 24, "no note data"
PY
python3 -I "$here/saturn_mid2seq.py" "$work/f1.mid" "$work/T1.SEQ" > /dev/null 2>&1 && fail "format-1 MIDI was accepted" || ok "mid2seq refuses format 1"

if [ "$fails" -ne 0 ]; then echo "$fails test(s) failed"; exit 1; fi
echo "all SEQ/TON tool tests passed"
