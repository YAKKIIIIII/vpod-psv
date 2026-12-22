#!/bin/sh
# Copies the Mage Icons (Apache 2.0, https://mageicons.com) that Astro uses into assets/icons/.
#   tools/sync_mage_icons.sh /path/to/mage-icons      (a clone of github.com/Mage-Icons/mage-icons)
# To add an icon: append "style astro-name|Mage File Name" below, re-run, then add an
# AS_MAGE(...) line in src/as_icons.c and a declaration in include/astro/as_icons.h.
set -e
SRC="$1/svg"
DST="$(cd "$(dirname "$0")/.." && pwd)/assets/icons"
[ -d "$SRC/stroke" ] || { echo "usage: $0 <mage-icons clone>"; exit 1; }
# astro/ holds Astro-authored icons in Mage style (e.g. shuffle, which Mage lacks): never touched here
rm -rf "$DST/stroke" "$DST/fill" && mkdir -p "$DST/stroke" "$DST/fill"
while IFS='|' read -r key name; do
  [ -z "$key" ] && continue
  style=${key%% *}; astro=${key#* }
  dir=$style; [ "$style" = fill ] && dir=bulk
  cp "$SRC/$dir/$name.svg" "$DST/$style/$astro.svg"
done <<'MAP'
fill play|Play
fill pause|Pause
fill prev|Previous
fill next|Next
fill heart|Heart
fill star|Star
stroke repeat|Exchange A
stroke volume|Volume Up
stroke queue|Playlist
stroke music|Music
stroke film|Video Player
stroke book|Book
stroke image|Image
stroke gamepad|Gameboy
stroke heart|Heart
stroke star|Star
stroke check|Check
stroke close|Multiply
stroke plus|Plus
stroke info|Information Circle
stroke warning|Exclamation Triangle
stroke clock|Clock
stroke home|Home 4
stroke grid|Dashboard
stroke list|Dash Menu
stroke search|Search
stroke gear|Settings
stroke folder|Folder
stroke download|Download
stroke trash|Trash
stroke refresh|Refresh
stroke more|Dots Horizontal
stroke moon|Moon
stroke sun|Sun
stroke wifi|Wifi
stroke user|User
stroke display|Television
stroke chevron-right|Chevron Right
stroke chevron-left|Chevron Left
stroke chevron-down|Chevron Down
stroke chevron-up|Chevron Up
MAP
cp "$1/License.txt" "$DST/LICENSE-MageIcons.txt"
echo "copied $(ls "$DST/stroke" | wc -l | tr -d ' ') stroke + $(ls "$DST/fill" | wc -l | tr -d ' ') fill icons"
