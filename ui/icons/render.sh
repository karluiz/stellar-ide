#!/bin/bash
# Renders icons from their SVG source to the 48px PNG the app loads (16–17px on screen at 2x and up).
#   ui/icons/render.sh NAME…       renders these (NAME without extension, e.g. nav-chat)
#   ui/icons/render.sh --all       renders every icon (a checkout leaves file times meaningless, so
#                                  there is no "only the stale ones": name what you changed)
#   ui/icons/render.sh --preview NAME…   also writes NAME-preview.png in the scratch folder given by
#                                        $PREVIEW_DIR (default /tmp): the icon at 96px and at 16px
#                                        blown up, on the Earth Dark header, for the 16px check
# Needs rsvg-convert (librsvg); the preview also needs ImageMagick.
set -euo pipefail
cd "$(dirname "$0")"
preview=0
if [ "${1:-}" = "--preview" ]; then preview=1; shift; fi
if [ "${1:-}" = "--all" ]; then
    set --
    for svg in *.svg; do set -- "$@" "${svg%.svg}"; done
fi
[ $# -gt 0 ] || { sed -n 2,9p "$(basename "$0")"; exit 2; }
for name in "$@"; do
    [ -f "$name.svg" ] || { echo "no $name.svg" >&2; exit 1; }
    rsvg-convert -w 48 -h 48 "$name.svg" -o "$name.png"
    echo "$name.png"
    if [ $preview -eq 1 ]; then
        out=${PREVIEW_DIR:-/tmp}
        rsvg-convert -w 96 -h 96 -b '#121815' "$name.svg" -o "$out/$name-96.png"
        rsvg-convert -w 16 -h 16 -b '#121815' "$name.svg" -o "$out/$name-16.png"
        magick "$out/$name-16.png" -filter point -resize 600% "$out/$name-16x.png"
        magick "$out/$name-96.png" "$out/$name-16x.png" -append "$out/$name-preview.png"
        rm -f "$out/$name-96.png" "$out/$name-16.png" "$out/$name-16x.png"
        echo "$out/$name-preview.png"
    fi
done
