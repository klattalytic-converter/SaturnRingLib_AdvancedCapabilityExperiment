#!/bin/sh
# Builds scu-dsp.html, scsp-dsp.html and the PDFs. Needs pandoc and, for the PDFs, node with playwright.
cd "$(dirname "$0")" || exit 1
for m in scu:"SCU DSP" scsp:"SCSP DSP"; do
  id=${m%%:*}; name=${m#*:}
  pandoc -f gfm -t html5 -s --css style/manual.css --include-before-body "style/cover-$id.html" \
    --metadata pagetitle="$name programmer's manual" "$id-dsp.md" -o "$id-dsp.html" || exit 1
done
[ -z "$NO_PDF" ] && node print-pdf.js
