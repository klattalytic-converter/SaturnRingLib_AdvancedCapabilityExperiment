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
"$srldspc" report "$mod/std/transform.sdsp" | grep -q "^lanes: 5 " && ok "report: transform fits 5 lanes" || fail "report transform"

if [ "$fails" -ne 0 ]; then echo "$fails test(s) failed"; exit 1; fi
echo "all srldsp tests passed"
