#!/usr/bin/env bash
# Turns icon-1024.png into HewnHome.icns (macOS only: uses sips and iconutil).
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
SET="$(mktemp -d)/HewnHome.iconset"
mkdir -p "$SET"
for size in 16 32 128 256 512; do
  sips -z $size $size "$HERE/icon-1024.png" --out "$SET/icon_${size}x${size}.png" >/dev/null
  sips -z $((size * 2)) $((size * 2)) "$HERE/icon-1024.png" --out "$SET/icon_${size}x${size}@2x.png" >/dev/null
done
iconutil -c icns "$SET" -o "$HERE/HewnHome.icns"
echo "Made $HERE/HewnHome.icns"
