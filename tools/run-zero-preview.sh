#!/bin/sh
# Native UI-only preview. The Linux/ALSA player and device audio code are untouched.
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
cd "$ROOT/sonix-player"
SDL_PREFIX=${SDL_PREFIX:-/opt/homebrew/opt/sdl2}
FT_PREFIX=${FT_PREFIX:-/opt/homebrew/opt/freetype}
if [ ! -f "$SDL_PREFIX/include/SDL2/SDL.h" ] || [ ! -f "$FT_PREFIX/include/freetype2/ft2build.h" ]; then
 echo 'Requires SDL2 and FreeType. Install using: brew install sdl2 freetype' >&2
 exit 1
fi
mkdir -p build_preview
cc -std=c11 -O2 -Wall -Wextra -Werror -I. -I"$SDL_PREFIX/include/SDL2" -I"$FT_PREFIX/include/freetype2" \
 preview/zero_preview.c src/gui/zero/design.c -L"$SDL_PREFIX/lib" -L"$FT_PREFIX/lib" \
 -lSDL2 -lfreetype -lm -o build_preview/sonix_zero_preview
if [ "${1:-}" = "--build-app" ]; then
 APP=build_preview/SonixZeroPreview.app
 mkdir -p "$APP/Contents/MacOS"
 cp build_preview/sonix_zero_preview "$APP/Contents/MacOS/sonix_zero_preview"
 cat > "$APP/Contents/Info.plist" <<'PLIST'
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
<key>CFBundleExecutable</key><string>sonix_zero_preview</string>
<key>CFBundleIdentifier</key><string>local.sonix.zero-preview</string>
<key>CFBundleName</key><string>SonixZeroPreview</string>
<key>CFBundlePackageType</key><string>APPL</string>
<key>NSHighResolutionCapable</key><true/>
</dict></plist>
PLIST
 echo "$ROOT/sonix-player/$APP"
 exit 0
fi
exec build_preview/sonix_zero_preview "$@"
