#!/bin/sh
# Disinstalla SecretBlox per Linux e rimette le FastFlag originali di Sober.
BIN="$HOME/.local/bin"
SHARE="$HOME/.local/share"
"$BIN/secretblox" --restore >/dev/null 2>&1 || true
"$BIN/secretblox" --quit >/dev/null 2>&1 || true
rm -f "$BIN/secretblox" "$SHARE/applications/secretblox.desktop" "${XDG_CONFIG_HOME:-$HOME/.config}/autostart/secretblox.desktop"
for s in 256 128 64 48 32; do rm -f "$SHARE/icons/hicolor/${s}x${s}/apps/secretblox.png"; done
rm -rf "$SHARE/secretblox" "${XDG_CONFIG_HOME:-$HOME/.config}/secretblox"
command -v kbuildsycoca6 >/dev/null 2>&1 && kbuildsycoca6 >/dev/null 2>&1 || true
echo "SecretBlox è stato disinstallato."
