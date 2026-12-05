#!/bin/bash
# Installs Grain Shaper for the current user and clears the macOS download quarantine.
set -e
cd "$(dirname "$0")"

NAME="Grain Shaper"
VST3_DIR="$HOME/Library/Audio/Plug-Ins/VST3"
AU_DIR="$HOME/Library/Audio/Plug-Ins/Components"
APP_DIR="$HOME/Applications"
mkdir -p "$VST3_DIR" "$AU_DIR" "$APP_DIR"

# Replace (never overwrite in place: macOS rejects a changed signed file it has already seen)
FX="Grain Shaper FX"
rm -rf "$VST3_DIR/$NAME.vst3" "$AU_DIR/$NAME.component" "$APP_DIR/$NAME.app" "$VST3_DIR/$FX.vst3" "$AU_DIR/$FX.component"
cp -R "$NAME.vst3" "$FX.vst3" "$VST3_DIR/"
cp -R "$NAME.component" "$FX.component" "$AU_DIR/"
cp -R "$NAME.app" "$APP_DIR/"
xattr -dr com.apple.quarantine "$VST3_DIR/$NAME.vst3" "$AU_DIR/$NAME.component" "$APP_DIR/$NAME.app" \
    "$VST3_DIR/$FX.vst3" "$AU_DIR/$FX.component" 2>/dev/null || true

killall -9 AudioComponentRegistrar 2>/dev/null || true

echo ""
echo "Installed Grain Shaper (instrument) and Grain Shaper FX (audio effect). Quit and reopen your DAW to rescan."
