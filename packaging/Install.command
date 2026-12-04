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
rm -rf "$VST3_DIR/$NAME.vst3" "$AU_DIR/$NAME.component" "$APP_DIR/$NAME.app"
cp -R "$NAME.vst3" "$VST3_DIR/"
cp -R "$NAME.component" "$AU_DIR/"
cp -R "$NAME.app" "$APP_DIR/"
xattr -dr com.apple.quarantine "$VST3_DIR/$NAME.vst3" "$AU_DIR/$NAME.component" "$APP_DIR/$NAME.app" 2>/dev/null || true

killall -9 AudioComponentRegistrar 2>/dev/null || true

echo ""
echo "Installed Grain Shaper (VST3, AU and standalone app). Quit and reopen your DAW to rescan."
