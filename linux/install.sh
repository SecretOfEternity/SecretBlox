#!/bin/sh
# Installa SecretBlox per Linux (motion blur e ottimizzazione per Roblox con Sober, su KDE Plasma).
# Solo per il tuo utente: niente sudo.
set -e
DIR=$(cd "$(dirname "$0")" && pwd)
BIN="$HOME/.local/bin"
SHARE="$HOME/.local/share"
APPS="$SHARE/applications"
AUTO="${XDG_CONFIG_HOME:-$HOME/.config}/autostart"
echo "== Installazione di SecretBlox =="

case "${XDG_CURRENT_DESKTOP:-}" in
  *KDE*) ;;
  *) echo "Attenzione: SecretBlox per Linux funziona su KDE Plasma; questo desktop sembra '${XDG_CURRENT_DESKTOP:-sconosciuto}'." ;;
esac
[ "${XDG_SESSION_TYPE:-}" = "wayland" ] || echo "Attenzione: serve la sessione Wayland di Plasma (questa sembra '${XDG_SESSION_TYPE:-sconosciuta}')."
command -v flatpak >/dev/null 2>&1 && flatpak info org.vinegarhq.Sober >/dev/null 2>&1 || echo "Nota: Sober non risulta installato (flatpak org.vinegarhq.Sober)."

mkdir -p "$BIN" "$APPS" "$AUTO" "$SHARE/secretblox"
"$BIN/secretblox" --quit >/dev/null 2>&1 || true
sleep 1
install -m 755 "$DIR/secretblox" "$BIN/secretblox"
if ! "$BIN/secretblox" --help >/dev/null 2>&1; then
  echo "Il programma pronto non parte su questa distribuzione: lo compilo dal sorgente..."
  sh "$DIR/sorgente/build.sh"
  install -m 755 "$DIR/sorgente/secretblox" "$BIN/secretblox"
fi
for s in 256 128 64 48 32; do
  mkdir -p "$SHARE/icons/hicolor/${s}x${s}/apps"
  install -m 644 "$DIR/icone/secretblox-$s.png" "$SHARE/icons/hicolor/${s}x${s}/apps/secretblox.png"
done
install -m 755 "$DIR/uninstall.sh" "$SHARE/secretblox/uninstall.sh"

cat > "$APPS/secretblox.desktop" <<DESK
[Desktop Entry]
Type=Application
Name=SecretBlox
GenericName=Motion blur per Roblox
Comment=Accende o spegne il motion blur di SecretBlox (Sober)
Exec="$BIN/secretblox" --toggle
Icon=secretblox
Categories=Game;Utility;
Keywords=roblox;sober;motion blur;
Actions=status;max;balanced;performance;auto;restore;uninstall;

[Desktop Action status]
Name=Cosa sta facendo SecretBlox
Exec="$BIN/secretblox" --status

[Desktop Action max]
Name=Profilo: qualità massima
Exec="$BIN/secretblox" --profile max

[Desktop Action balanced]
Name=Profilo: bilanciato
Exec="$BIN/secretblox" --profile balanced

[Desktop Action performance]
Name=Profilo: prestazioni massime
Exec="$BIN/secretblox" --profile performance

[Desktop Action auto]
Name=Profilo: automatico
Exec="$BIN/secretblox" --profile auto

[Desktop Action restore]
Name=Ripristina le FastFlag originali di Sober
Exec="$BIN/secretblox" --restore

[Desktop Action uninstall]
Name=Disinstalla SecretBlox
Exec=sh "$SHARE/secretblox/uninstall.sh"
DESK

cat > "$AUTO/secretblox.desktop" <<DESK
[Desktop Entry]
Type=Application
Name=SecretBlox
Comment=Motion blur e ottimizzazione per Roblox (Sober)
Exec="$BIN/secretblox"
Icon=secretblox
X-KDE-autostart-phase=2
NoDisplay=true
DESK

command -v kbuildsycoca6 >/dev/null 2>&1 && kbuildsycoca6 >/dev/null 2>&1 || true
command -v kbuildsycoca5 >/dev/null 2>&1 && kbuildsycoca5 >/dev/null 2>&1 || true
nohup "$BIN/secretblox" >/dev/null 2>&1 &
echo
echo "Fatto! SecretBlox è attivo e partirà da solo a ogni accesso."
echo "La prima volta che apri Sober, KDE ti chiede quale finestra condividere:"
echo "scegli Sober e spunta 'Consenti il ripristino' (o simile), così non te lo chiede più."
echo "Nel menu delle applicazioni trovi 'SecretBlox' (clic = accendi/spegni) e, col tasto destro, profili e altre opzioni."
