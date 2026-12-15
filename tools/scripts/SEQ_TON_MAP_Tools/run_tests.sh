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

# 3. With the real music of the sample: the map generator reproduces the shipped CUSTOM.MAP (48 bytes of entries), and the
#    converter reproduces FF7.SEQ from FF7_Battle.mid byte for byte.
data="$here/../../../Samples/Sound - SEQ/cd/data"
python3 -I "$here/saturn_map_generator.py" "$data" "$work/real.MAP" > /dev/null
[ "$(od -An -v -tx1 -N48 "$work/real.MAP" | tr -d ' \n')" = "$(od -An -v -tx1 -N48 "$data/CUSTOM.MAP" | tr -d ' \n')" ] && ok "map generator: sample data gives the shipped CUSTOM.MAP" || fail "sample map"
python3 -I "$here/saturn_mid2seq.py" "$here/FF7_Battle.mid" "$work/FF7.SEQ" > /dev/null
cmp -s "$work/FF7.SEQ" "$data/FF7.SEQ" && ok "mid2seq: FF7_Battle.mid gives FF7.SEQ byte for byte" || fail "FF7.SEQ differs"

# 4. avr window: banks must end at or below --avr-window-base.
python3 -I "$here/saturn_map_generator.py" "$data" "$work/avr.MAP" --avr-window-base 0x5E000 > "$work/avr.out" && fail "sample data was accepted under the avr window" || { grep -q "MUSIC.TON: 247350 bytes, 87670 over" "$work/avr.out" && grep -q "at most 159680 bytes" "$work/avr.out" && ok "avr clamp: refuses the 247 KB TON, budget 159680 bytes at 0x5E000" || fail "avr clamp output: $(cat "$work/avr.out")"; }
mkdir "$work/small"
python3 -I - "$work/small" <<'PY'
import sys
open(sys.argv[1] + "/S.SEQ", "wb").write(bytes(41043))
open(sys.argv[1] + "/S.TON", "wb").write(bytes(159680))
PY
python3 -I "$here/saturn_map_generator.py" "$work/small" "$work/small.MAP" --avr-window-base 0x5E000 > "$work/small.out" && grep -q "0 bytes spare" "$work/small.out" && ok "avr clamp: a 159680-byte TON fits exactly under 0x5E000" || fail "small bank"
python3 -I "$here/saturn_map_generator.py" "$work/small" "$work/small2.MAP" --avr-window-base 0x5E000 --reserve 4096 > /dev/null && fail "--reserve ignored" || ok "--reserve takes bytes off the budget"
[ "$(sh "$here/check_map.sh" "$work/small.MAP" 0x5E000)" = "ok" ] && ok "check_map.sh: map under the window" || fail "check_map ok"
[ "$(sh "$here/check_map.sh" "$work/small.MAP" 0x5D000)" = "over 385024 380928" ] && ok "check_map.sh: map over the limit" || fail "check_map over: $(sh "$here/check_map.sh" "$work/small.MAP" 0x5D000)"
[ "$(sh "$here/check_map.sh" "$work/none.MAP" 0x5E000)" = "missing" ] && ok "check_map.sh: no map" || fail "check_map missing"

# 5. The make-time check in modules_extra/avr/module.mk (clamp by default, off on request).
repo="$(cd "$here/../../.." && pwd)"
mkdir -p "$work/proj/cd/data"
cat > "$work/proj/Makefile" <<MK
SDK_ROOT = $repo/saturnringlib
SRL_ENABLE_AUDIO_SEQ_SUPPORT = 1
include $repo/modules_extra/avr/module.mk
all:
	@echo seq=\$(SRL_ENABLE_AUDIO_SEQ_SUPPORT)
MK
cp "$work/small.MAP" "$work/proj/cd/data/CUSTOM.MAP"
[ "$(make -s -C "$work/proj" 2>&1)" = "seq=1" ] && ok "avr module.mk: a map under the window builds" || fail "make with a fitting map"
cp "$work/real.MAP" "$work/proj/cd/data/CUSTOM.MAP"
make -s -C "$work/proj" > "$work/make.out" 2>&1 && fail "make accepted a map over the window" || { grep -q "avr window starts at 385024" "$work/make.out" && ok "avr module.mk: a map over the window stops the build" || fail "make message: $(cat "$work/make.out")"; }
[ "$(make -s -C "$work/proj" SRL_SEQ_WITH_AVR=off 2>&1)" = "seq=0" ] && ok "avr module.mk: SRL_SEQ_WITH_AVR=off turns SEQ/TON off" || fail "make off"

if [ "$fails" -ne 0 ]; then echo "$fails test(s) failed"; exit 1; fi
echo "all SEQ/TON tool tests passed"
