#!/bin/bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
output=${1:-"$root/norma.html"}
case "$output" in /*) ;; *) output="$PWD/$output" ;; esac
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
cp -R "$root/src" "$root/data" "$work/"
cp "$root/tools/web/"{build-shell.py,shell-template.html} "$work/"
cp "$root/tools/web/main_web.cpp" "$work/src/"
cd "$work"
patch -s -p1 < "$root/tools/web/browser.patch"
python3 build-shell.py
em++ -std=c++17 -O2 -DNORMA_SYSTEM_SDL_HEADERS --use-port=sdl2 \
    -sMIN_WEBGL_VERSION=2 -sMAX_WEBGL_VERSION=2 -sENVIRONMENT=web \
    -sALLOW_MEMORY_GROWTH=1 -sINITIAL_MEMORY=67108864 -sEXIT_RUNTIME=0 \
    -sSINGLE_FILE=1 -sMINIFY_HTML=0 -sFORCE_FILESYSTEM=1 -sASSERTIONS=1 \
    --shell-file shell.html \
    src/main_web.cpp src/engine/{renderer,font,texgen,audio}.cpp \
    src/core/{balance,game_state,scenarios,tasks}.cpp \
    src/game/{level,terminal,game,scenes}.cpp -o "$output"

{
    printf '\n<!-- Third-party notices\n'
    for notice in GNU-Unifont SDL2 Emscripten; do
        printf '\n%s\n' "$notice"
        cat "$root/licenses/$notice.txt"
    done
    cat "$root/data/audio/effects/SOURCES.md"
    printf '\n-->\n'
} >> "$output"
