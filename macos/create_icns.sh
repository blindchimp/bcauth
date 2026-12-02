#!/bin/bash
# Convert one of the PNGs in macos/icons to the macOS app icon.
# Usage: ./create_icns.sh [path/to/icon.png]
# Defaults to the flat blue shield.

set -euo pipefail

cd "$(dirname "$0")"
SRC="${1:-icons/bcauth-2-flat.png}"

if [ ! -f "$SRC" ]; then
    echo "Error: $SRC not found"
    exit 1
fi

ICONSET="icon.iconset"
rm -rf "$ICONSET"
mkdir -p "$ICONSET"

resize() {
    sips -z "$1" "$1" "$SRC" --out "$ICONSET/$2" >/dev/null
}

resize 16   icon_16x16.png
resize 32   icon_16x16@2x.png
resize 32   icon_32x32.png
resize 64   icon_32x32@2x.png
resize 128  icon_128x128.png
resize 256  icon_128x128@2x.png
resize 256  icon_256x256.png
resize 512  icon_256x256@2x.png
resize 512  icon_512x512.png
resize 1024 icon_512x512@2x.png

iconutil -c icns "$ICONSET" -o icon.icns
rm -rf "$ICONSET"
cp "$SRC" icon.png

echo "Created macos/icon.icns from $SRC"
