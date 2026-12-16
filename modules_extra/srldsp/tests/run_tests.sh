#!/bin/sh
# Host tests for srldspc. Needs g++ (C++20), gcc and od. Run from anywhere.
set -eu
here="$(cd "$(dirname "$0")" && pwd)"
mod="$(cd "$here/.." && pwd)"
repo="$(cd "$mod/../.." && pwd)"
work="${TMPDIR:-/tmp}/srldsp-tests.$$"
mkdir -p "$work/out"
trap 'rm -rf "$work"' EXIT

SRLDSPC_CACHE="$work/cache" "$mod/tool/srldspc.sh" help > /dev/null
srldspc="$work/cache/srldspc"
fails=0
fail() { echo "FAIL: $*"; fails=$((fails + 1)); }
ok() { echo "ok:   $*"; }

# 1. Round trip: disassemble every image, build the source again, the bytes must match.
gcc -std=c11 -Wall -Wextra -DAVR_RING_RBL=2 -Wno-int-to-pointer-cast -I"$repo/modules_extra/avr/src" -I"$repo/modules_extra/avr/INC" \
    "$here/dump_geo.c" "$repo/modules_extra/avr/src/avr_geo2.c" "$repo/modules_extra/avr/src/avr_dsp_program.c" -o "$work/dump_geo"
for n in 1 3 5; do
    "$work/dump_geo" "$n" "$work/geo$n.exb"
done
for f in "$repo"/modules/sgl/DSP/*.EXB "$work"/geo*.exb; do
    name=$(basename "$f"); name=${name%.*}
    [ "$f" = "$work/$name.exb" ] || cp "$f" "$work/$name.exb"
    if ! "$srldspc" disasm "$work/$name.exb" -o "$work/$name.sdsp" 2> "$work/$name.err"; then fail "disasm $name"; continue; fi
    if [ -s "$work/$name.err" ]; then fail "$name: $(cat "$work/$name.err")"; continue; fi
    if ! "$srldspc" build "$work/$name.sdsp" -o "$work/out" 2>&1; then fail "build $name"; continue; fi
    if cmp -s "$work/$name.exb" "$work/out/$name.exb"; then ok "round trip $name"; else fail "round trip $name differs"; fi
    "$srldspc" check "$work/$name.exb" > /dev/null 2>&1 || fail "check $name.exb"
done

# 2. Each bad source must be refused with its expected message.
for f in "$here"/bad/*.sdsp; do
    name=$(basename "$f" .sdsp)
    want=$(sed -n '1s|^// expect: ||p' "$f")
    if "$srldspc" check "$f" > "$work/bad.out" 2> "$work/bad.err"; then
        fail "bad/$name was accepted"
    elif grep -qF -- "$want" "$work/bad.err"; then
        ok "bad/$name"
    else
        fail "bad/$name: wanted '$want', got: $(cat "$work/bad.err")"
    fi
done

for f in "$here"/bad_kernel/*.sdsp; do
    name=$(basename "$f" .sdsp)
    want=$(sed -n '1s|^// expect: ||p' "$f")
    if "$srldspc" check "$f" > "$work/bad.out" 2> "$work/bad.err"; then
        fail "bad_kernel/$name was accepted"
    elif grep -qF -- "$want" "$work/bad.err"; then
        ok "bad_kernel/$name"
    else
        fail "bad_kernel/$name: wanted '$want', got: $(cat "$work/bad.err")"
    fi
done

# 3. The names test must build to the expected listing.
"$srldspc" build "$here/good/names.sdsp" -o "$work/out" -D UNUSED=1 2>&1 || fail "good/names build"
if diff -u "$here/good/names.lst" "$work/out/names.lst" > "$work/names.diff"; then ok "good/names listing"; else fail "good/names listing"; cat "$work/names.diff"; fi
"$srldspc" build "$here/good/names.sdsp" -o "$work/out" -D FIRST=3 -q 2>&1 && grep -q "temp\[3\] = out" "$work/out/names.lst" && ok "-D overrides a const in .sdsp" || fail "-D FIRST in .sdsp"
"$srldspc" build "$here/good/names.sdsp" -o "$work/out" --nofl-bit 15 -q 2>&1 && ok "nofl-bit 15 builds" || fail "nofl-bit 15"
"$srldspc" check "$here/good/readme.sdsp" -q > /dev/null 2>&1 && ok "good/readme builds" || fail "good/readme"

# 4. run: a gain of one half on an impulse, and DLY's echoes.
word() { od -An -t d2 -j "$2" -N 2 "$1" | tr -d ' '; }   # 16-bit sample at a byte offset of a WAV file
"$srldspc" run "$here/good/gain.sdsp" --impulse --out "$work/gain.wav" > /dev/null
v=$(word "$work/gain.wav" 44)
[ "$v" = "16383" ] && ok "run gain: impulse 32767 gives 16383" || fail "run gain gave $v"
"$srldspc" run "$work/DLY.exb" --impulse --tail 1 --out "$work/dly.wav" > /dev/null
l0=$(word "$work/dly.wav" 44)
l1=$(word "$work/dly.wav" $((44 + 12286 * 4)))
r1=$(word "$work/dly.wav" $((44 + 11263 * 4 + 2)))
[ "$l0" = "18006" ] && [ "$l1" = "14729" ] && [ "$r1" = "14729" ] && ok "run DLY: echoes at 12286 (L) and 11263 (R)" || fail "run DLY gave $l0 $l1 $r1"

# 5. Kernels: compile the standard ones, run them on the SCSP model through avr's lane builder, compare with C references.
mkdir -p "$work/kern"
for k in transform light scale_bias lerp half; do
    "$srldspc" build "$mod/std/$k.sdsp" -o "$work/kern" || fail "build std/$k"
done
if gcc -std=c11 -Wall -Wextra -Werror -DAVR_RING_RBL=2 -Wno-int-to-pointer-cast -I"$work/kern" -I"$repo/modules_extra/avr/INC" \
       -I"$repo/modules_extra/avr/src" -I"$repo/modules_extra/avr/test" "$here/kernel_test.c" \
       "$repo/modules_extra/avr/src/avr_kernel.c" "$repo/modules_extra/avr/src/avr_geo2.c" "$repo/modules_extra/avr/src/avr_dsp_program.c" \
       "$repo/modules_extra/avr/test/scspdsp_sim.c" -o "$work/kernel_test" 2> "$work/kernel_test.err"; then
    if "$work/kernel_test" > "$work/kernel_test.out"; then ok "kernels on the SCSP model: $(tail -1 "$work/kernel_test.out")"; else fail "kernels"; cat "$work/kernel_test.out"; fi
else
    fail "kernel test did not compile"; cat "$work/kernel_test.err"
fi
# bright (two inline fns and a pipeline) must build to the lane words of the same kernel written out.
"$srldspc" build "$here/good/bright.sdsp" -o "$work/kern" && "$srldspc" build "$here/good/bright_explicit.sdsp" -o "$work/kern" || fail "build good/bright"
sed 's/bright_explicit/bright/g; s/BRIGHT_EXPLICIT/BRIGHT/g' "$work/kern/bright_explicit.sdsp.h" > "$work/kern/bright_explicit.norm.h"
cmp -s "$work/kern/bright.sdsp.h" "$work/kern/bright_explicit.norm.h" && ok "good/bright: same lane words as the explicit kernel" || fail "good/bright differs from bright_explicit"
"$srldspc" report "$mod/std/transform.sdsp" | grep -q "^lanes: 5 " && ok "report: transform fits 5 lanes" || fail "report transform"

# 6. SCU dialect. winder and winder2 assemble (through srldspc) to the words in winder's header, and disassemble back exactly.
winder="$repo/modules_extra/winder"
for p in winder winder2; do
    "$srldspc" build "$winder/asm/$p.asm" -o "$work/out" -q || { fail "build $p.asm"; continue; }
    python3 -I - "$work/out/$p.bin" "$winder/INC/winder_dsp.h" "${p}_program" <<'PY' && ok "SCU $p.asm: words equal INC/winder_dsp.h" || fail "SCU $p.asm differs from winder_dsp.h"
import re, struct, sys
binf, header, name = sys.argv[1:]
b = open(binf, 'rb').read()
got = list(struct.unpack('>%dI' % (len(b) // 4), b))
m = re.search(name + r'\s*\[[^\]]*\]\s*=\s*\{(.*?)\};', open(header).read().lower(), re.S)
want = [int(x, 16) for x in re.findall(r'0x([0-9a-f]{8})', m.group(1))]
sys.exit(0 if got == want else 1)
PY
    "$srldspc" disasm "$work/out/$p.bin" -o "$work/$p.dis.asm"
    "$srldspc" build "$work/$p.dis.asm" -o "$work/rt" -q 2>/dev/null || { mkdir -p "$work/rt"; "$srldspc" build "$work/$p.dis.asm" -o "$work/rt" -q; }
    cmp -s "$work/out/$p.bin" "$work/rt/$p.dis.bin" && ok "SCU $p: disasm then build gives the same words" || fail "SCU $p disasm round trip"
done

# The simulator against a C model of winder and winder2 (1000 random cases each), and the SEGA unsigned divide.
if g++ -O2 -std=c++20 -Wall -Wextra -o "$work/scu_winder_test" "$here/scu_winder_test.cpp" "$mod/tool/scu.cpp" 2> "$work/swt.err"; then
    if "$work/scu_winder_test" "$work/out/winder.bin" "$work/out/winder2.bin" 1000 > "$work/swt.out"; then ok "SCU simulator vs C model: $(tr '\n' ';' < "$work/swt.out")"; else fail "SCU winder model"; cat "$work/swt.out"; fi
else
    fail "scu_winder_test did not compile"; cat "$work/swt.err"
fi
udiv="$repo/modules_extra/scudsp/tools/sega/udiv.asm"
for pair in "649 49" "100 7" "1000 10" "5 9" "7 7" "65535 3" "1 1"; do
    set -- $pair
    sed "s/^[[:space:]]*DVE = 649/DVE = $1/; s/^[[:space:]]*DVI = 49/DVI = $2/" "$udiv" > "$work/udiv.asm"
    q=$("$srldspc" run "$work/udiv.asm" --ram 1:1:1 -q 2>&1 | sed -n 's/^ram1\[1\] = \(-\{0,1\}[0-9]*\) .*/\1/p')
    [ "$q" = "$(($1 / $2))" ] && ok "SCU udiv $1/$2 = $q" || fail "SCU udiv $1/$2 gave '$q'"
done

# The .udsp front end: constants and asm blocks; scale.udsp triples 16 words.
"$srldspc" build "$here/good/scale.udsp" -o "$work/out" -q || fail "build scale.udsp"
grep -q "SRLDSP_SCALE_WORDS 22" "$work/out/scale.udsp.h" && grep -q "SCALE_COUNT 16LL" "$work/out/scale.udsp.h" && ok "scale.udsp header" || fail "scale.udsp header"
python3 -I -c "import struct,sys; open(sys.argv[1],'wb').write(struct.pack('>16i', *[(i-8)*1000+7 for i in range(16)]))" "$work/in.bin"
"$srldspc" run "$here/good/scale.udsp" --load 0x06000000:"$work/in.bin" --dump 0x06000000:64:"$work/scaled.bin" -q > "$work/scale.out" || fail "run scale.udsp"
python3 -I - "$work/in.bin" "$work/scaled.bin" <<'PY' && ok "run scale.udsp: 16 words times 3" || fail "scale.udsp output"
import struct, sys
a = struct.unpack('>16i', open(sys.argv[1], 'rb').read()); b = struct.unpack('>16i', open(sys.argv[2], 'rb').read())
sys.exit(0 if all(b[i] == 3 * a[i] for i in range(16)) else 1)
PY
"$srldspc" build "$here/good/scale.udsp" -o "$work/out" -D COUNT=8 -q && grep -q "SCALE_COUNT 8LL" "$work/out/scale.udsp.h" && ok "-D overrides a const" || fail "-D COUNT"

# Checker: each bad source is refused with its message; a long program and a wrapping DMA are caught too.
for f in "$here"/bad_scu/*.udsp; do
    name=$(basename "$f" .udsp)
    want=$(sed -n '1s|^// expect: ||p' "$f")
    if "$srldspc" check "$f" > "$work/bad.out" 2> "$work/bad.err"; then
        fail "bad_scu/$name was accepted"
    elif grep -qF -- "$want" "$work/bad.err"; then
        ok "bad_scu/$name"
    else
        fail "bad_scu/$name: wanted '$want', got: $(cat "$work/bad.err")"
    fi
done
{ echo "asm {"; i=0; while [ $i -lt 257 ]; do echo "    nop"; i=$((i + 1)); done; echo "    end"; echo "}"; } > "$work/long.udsp"
"$srldspc" check "$work/long.udsp" > /dev/null 2> "$work/long.err" && fail "259-word program was accepted" || { grep -qF "program RAM holds 256" "$work/long.err" && ok "bad_scu/too_long" || fail "too_long: $(cat "$work/long.err")"; }
printf 'asm {\n    mov 0,ct0\n    dma2 d0,mc0,100\n    end\n}\n' > "$work/wrap.udsp"
"$srldspc" check "$work/wrap.udsp" > /dev/null 2> "$work/wrap.err" && grep -qF "CT wraps" "$work/wrap.err" && ok "DMA of 100 words warns" || fail "wrap warning: $(cat "$work/wrap.err")"

if [ "$fails" -ne 0 ]; then echo "$fails test(s) failed"; exit 1; fi
echo "all srldsp tests passed"
