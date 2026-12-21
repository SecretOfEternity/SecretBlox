#!/bin/sh
# Uninstalls SecretBlox for Linux and puts Sober's original FastFlags back.
# Disinstalla SecretBlox per Linux e rimette le FastFlag originali di Sober.
BIN="$HOME/.local/bin"
SHARE="$HOME/.local/share"
case "${LC_ALL:-${LC_MESSAGES:-${LANG:-}}}" in it*) IT=1 ;; *) IT= ;; esac
"$BIN/secretblox" --restore >/dev/null 2>&1 || true
"$BIN/secretblox" --quit >/dev/null 2>&1 || true
"$BIN/secretblox" --remove-layer >/dev/null 2>&1 || true
rm -f "$BIN/secretblox" "$BIN/secretblox-gui" "$SHARE/applications/secretblox.desktop" "${XDG_CONFIG_HOME:-$HOME/.config}/autostart/secretblox.desktop"
for s in 256 128 64 48 32; do rm -f "$SHARE/icons/hicolor/${s}x${s}/apps/secretblox.png"; done
rm -rf "$SHARE/secretblox" "${XDG_CONFIG_HOME:-$HOME/.config}/secretblox"
command -v kbuildsycoca6 >/dev/null 2>&1 && kbuildsycoca6 >/dev/null 2>&1 || true
if [ -n "$IT" ]; then echo "SecretBlox è stato disinstallato. Riapri Sober per toglierlo anche da lì."; else echo "SecretBlox has been uninstalled. Restart Sober to remove it from there too."; fi
