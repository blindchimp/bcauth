#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
S=1024
PATH1="M 512,66 C 606,112 702,138 806,150 C 819,152 828,162 828,176 L 828,470 C 828,654 738,798 512,950 C 286,798 196,654 196,470 L 196,176 C 196,162 205,152 218,150 C 322,138 418,112 512,66 Z"

# Requires ImageMagick (`magick`).
# shield mask
magick -size ${S}x${S} xc:black -fill white -stroke none -draw "path '${PATH1}'" mask.png

# greenguy sprite, lime keyed out, nearest-neighbour scaled
magick greenguy.png -transparent '#00ff00' -filter point -resize 200x200 sprite.png

# badge: green circle + white ring + greenguy clipped to green area
BCX=662; BCY=704; BR=112
magick -size ${S}x${S} xc:none -fill white -draw "circle $BCX,$BCY $BCX,$((BCY+BR+7))" \
  -fill '#00dd25' -draw "circle $BCX,$BCY $BCX,$((BCY+BR))" badge_base.png
magick -size ${S}x${S} xc:black -fill white -draw "circle $BCX,$BCY $BCX,$((BCY+BR))" badge_clip_mask.png
magick -size ${S}x${S} xc:none sprite.png -geometry +$((BCX-103))+$((BCY-103)) -compose over -composite \
  \( badge_clip_mask.png -alpha copy \) -compose DstIn -composite sprite_clipped.png
magick badge_base.png sprite_clipped.png -compose over -composite badge.png

# make a variant: "$1" output, "$2" top color, "$3" bottom color, "$4" rim color
make_variant() {
  out=$1; top=$2; bot=$3; rim=$4
  magick -size ${S}x${S} gradient:"$top-$bot" grad.png
  magick grad.png \( mask.png -alpha off \) -alpha off -compose CopyOpacity -composite fill.png
  if [ "$rim" != "none" ]; then
    magick -size ${S}x${S} xc:none -fill none -stroke "$rim" -strokewidth 8 -draw "path '${PATH1}'" rim.png
  else
    magick -size ${S}x${S} xc:none rim.png
  fi
  # soft shadow
  magick fill.png -alpha extract -blur 0x18 -evaluate multiply 0.45 shadow_alpha.png
  magick -size ${S}x${S} xc:black shadow_alpha.png -alpha off -compose CopyOpacity -composite shadow.png
  magick -size ${S}x${S} xc:none shadow.png -geometry +0+12 -compose over -composite \
    fill.png -compose over -composite rim.png -compose over -composite badge.png -compose over -composite "$out"
}

make_variant bcauth-1-sky.png    '#74C8FF' '#0A3A86' 'rgba(205,236,255,0.9)'
make_variant bcauth-2-flat.png   '#4A9BEA' '#2F7FE0' 'none'
make_variant bcauth-3-navy.png   '#2E5FA8' '#0B1E4B' 'rgba(180,215,255,0.9)'
make_variant bcauth-4-light.png  '#8FD0FF' '#3D8FE0' 'rgba(255,255,255,0.9)'
