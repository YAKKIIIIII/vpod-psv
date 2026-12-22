#!/bin/sh
# Desktop screenshot for design review (GPU-rendered, like the Vita).
#   tools/shot.sh out.png "r,r,ok" [VAR=value ...]   e.g. MIXTAPE_SCREEN=now MIXTAPE_VIEW=folders MIXTAPE_TAB=1
cd "$(dirname "$0")/.." || exit 1
out="$1"; script="$2"; shift 2
case "$out" in /*) ;; *) out="$PWD/$out" ;; esac
mkdir -p build/data-shot; rm -f build/data-shot/queue.txt
cd build || exit 1
env ASTRO_ASSETS="$PWD/../../astro" MIXTAPE_DATA="$PWD/data-shot" MIXTAPE_LIBRARY=music ASTRO_SHOT=1 \
    MC_SHOT="$out" MC_SCRIPT="$script" "$@" ./mixtape
