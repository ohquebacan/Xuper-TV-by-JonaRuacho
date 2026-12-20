#!/bin/sh
# Category icons for XuperTV NX: Lucide (https://lucide.dev, ISC license, licenses/ISC-Lucide.txt).
# Usage: tools/make_category_icons.sh <folder with lucide .svg files>
# Writes white 52 px PNGs to romfs/icons/ (needs rsvg-convert from librsvg).
set -e
src="$1"; out="$(dirname "$0")/../romfs/icons"; mkdir -p "$out"
for f in "$src"/*.svg; do
  name=$(basename "$f" .svg)
  sed -e 's/currentColor/#ffffff/' -e 's/stroke-width="2"/stroke-width="1.75"/' "$f" | rsvg-convert -w 52 -h 52 -o "$out/$name.png"
done
