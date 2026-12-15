#!/bin/sh
# Host test for scudsp-asm.sh: the DMAH fix, and winder's programs against INC/winder_dsp.h.
set -eu
here="$(cd "$(dirname "$0")" && pwd)"
asm="$here/../tools/scudsp-asm.sh"
winder="$here/../../winder"
out="$(mktemp -d)"
trap 'rm -rf "$out"' EXIT

echo 'DMAH2 D0,MC0,8' > "$out/dmah.asm"
"$asm" "$out/dmah.asm" "$out/dmah.bin"
got="$(od -An -tx1 "$out/dmah.bin" | tr -d ' \n')"
[ "$got" = "c0014008" ] || { echo "DMAH2 assembled to $got, expected c0014008"; exit 1; }

for p in winder winder2; do
    "$asm" -s "$winder/asm/$p.asm" "$out/$p.inc"
    python3 -I - "$out/$p.inc" "$winder/INC/winder_dsp.h" "${p}_program" <<'PY'
import re, sys
inc, header, name = sys.argv[1:]
want = re.findall(r'0x[0-9a-f]{8}', open(inc).read().lower())
text = open(header).read().lower()
m = re.search(name + r'\s*\[[^\]]*\]\s*=\s*\{(.*?)\};', text, re.S)
have = re.findall(r'0x[0-9a-f]{8}', m.group(1))
if have != want:
    sys.exit(f"{name}: header has {len(have)} words, assembler gives {len(want)}, or they differ")
print(f"{name}: {len(have)} words match")
PY
done
echo "scudsp-asm tests passed"
