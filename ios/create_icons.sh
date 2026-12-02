#!/bin/bash
# Generate the iOS app icon from one of the 1024x1024 shield PNGs.
# iOS icons must be opaque squares, so the transparent source is flattened
# onto a solid background (the App Store rejects icons with an alpha channel).
# Usage: ./create_icons.sh [path/to/icon.png]
# Defaults to the flat blue shield, matching the macOS icon.

set -euo pipefail

cd "$(dirname "$0")"
SRC="${1:-../macos/icons/bcauth-2-flat.png}"
BG="#0b1b2b"
OUT="Assets.xcassets/AppIcon.appiconset"

if [ ! -f "$SRC" ]; then
    echo "Error: $SRC not found"
    exit 1
fi

mkdir -p "$OUT"

# 1024x1024 is the only size a modern Xcode asset catalog needs; actool
# derives the smaller variants.
magick "$SRC" \
    -background "$BG" -alpha remove -alpha off \
    -resize 1024x1024 \
    "$OUT/AppIcon-1024.png"

echo "Created ios/$OUT/AppIcon-1024.png from $SRC"
