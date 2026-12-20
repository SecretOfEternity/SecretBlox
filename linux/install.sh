#!/bin/sh
# SecretBlox for Linux (Sober): installs for your user only, no sudo.
# SecretBlox per Linux (Sober): si installa solo per il tuo utente, senza sudo.
set -e
DIR=$(cd "$(dirname "$0")" && pwd)
BIN="$HOME/.local/bin"
SHARE="$HOME/.local/share"
APPS="$SHARE/applications"
AUTO="${XDG_CONFIG_HOME:-$HOME/.config}/autostart"
case "${LC_ALL:-${LC_MESSAGES:-${LANG:-}}}" in it*) IT=1 ;; *) IT= ;; esac
say() { if [ -n "$IT" ]; then echo "$1"; else echo "$2"; fi; }

say "== Installazione di SecretBlox ==" "== Installing SecretBlox =="
if ! command -v flatpak >/dev/null 2>&1 || ! flatpak info org.vinegarhq.Sober >/dev/null 2>&1; then
  say "Nota: Sober non risulta installato (flatpak org.vinegarhq.Sober)." "Note: Sober does not seem to be installed (flatpak org.vinegarhq.Sober)."
fi

mkdir -p "$BIN" "$APPS" "$AUTO" "$SHARE/secretblox"
"$BIN/secretblox" --quit >/dev/null 2>&1 || true
sleep 1
install -m 755 "$DIR/secretblox" "$BIN/secretblox"
install -m 755 "$DIR/libsecretblox_vk.so" "$SHARE/secretblox/libsecretblox_vk.so"
if ! "$BIN/secretblox" --help >/dev/null 2>&1; then
  say "Il programma pronto non parte su questa distribuzione: lo compilo dal sorgente..." \
      "The ready-made program does not run on this distribution: building it from source..."
  sh "$DIR/sorgente/build.sh"
  install -m 755 "$DIR/sorgente/secretblox" "$BIN/secretblox"
  install -m 755 "$DIR/sorgente/libsecretblox_vk.so" "$SHARE/secretblox/libsecretblox_vk.so"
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
GenericName=Motion blur for Roblox
GenericName[it]=Motion blur per Roblox
GenericName[ro]=Motion blur pentru Roblox
GenericName[es]=Motion blur para Roblox
GenericName[pt]=Motion blur para o Roblox
GenericName[fr]=Motion blur pour Roblox
Comment=Turns SecretBlox's motion blur on or off (Sober)
Comment[it]=Accende o spegne il motion blur di SecretBlox (Sober)
Comment[ro]=Pornește sau oprește motion blur-ul SecretBlox (Sober)
Comment[es]=Activa o desactiva el motion blur de SecretBlox (Sober)
Comment[pt]=Liga ou desliga o motion blur do SecretBlox (Sober)
Comment[fr]=Active ou désactive le motion blur de SecretBlox (Sober)
Exec="$BIN/secretblox" --toggle
Icon=secretblox
Categories=Game;Utility;
Keywords=roblox;sober;motion blur;
Actions=status;update;max;balanced;performance;auto;restore;uninstall;

[Desktop Action status]
Name=What SecretBlox is doing
Name[it]=Cosa sta facendo SecretBlox
Name[ro]=Ce face SecretBlox
Name[es]=Qué está haciendo SecretBlox
Name[pt]=O que o SecretBlox está a fazer
Name[pt_BR]=O que o SecretBlox está fazendo
Name[fr]=Ce que fait SecretBlox
Exec="$BIN/secretblox" --status

[Desktop Action update]
Name=Update SecretBlox
Name[it]=Aggiorna SecretBlox
Name[ro]=Actualizează SecretBlox
Name[es]=Actualizar SecretBlox
Name[pt]=Atualizar o SecretBlox
Name[fr]=Mettre à jour SecretBlox
Exec="$BIN/secretblox" --update

[Desktop Action max]
Name=Profile: max quality
Name[it]=Profilo: qualità massima
Name[ro]=Profil: calitate maximă
Name[es]=Perfil: calidad máxima
Name[pt]=Perfil: qualidade máxima
Name[fr]=Profil : qualité maximale
Exec="$BIN/secretblox" --profile max

[Desktop Action balanced]
Name=Profile: balanced
Name[it]=Profilo: bilanciato
Name[ro]=Profil: echilibrat
Name[es]=Perfil: equilibrado
Name[pt]=Perfil: equilibrado
Name[fr]=Profil : équilibré
Exec="$BIN/secretblox" --profile balanced

[Desktop Action performance]
Name=Profile: max performance
Name[it]=Profilo: prestazioni massime
Name[ro]=Profil: performanță maximă
Name[es]=Perfil: rendimiento máximo
Name[pt]=Perfil: desempenho máximo
Name[fr]=Profil : performances max
Exec="$BIN/secretblox" --profile performance

[Desktop Action auto]
Name=Profile: automatic
Name[it]=Profilo: automatico
Name[ro]=Profil: automat
Name[es]=Perfil: automático
Name[pt]=Perfil: automático
Name[fr]=Profil : automatique
Exec="$BIN/secretblox" --profile auto

[Desktop Action restore]
Name=Restore Sober's original FastFlags
Name[it]=Ripristina le FastFlag originali di Sober
Name[ro]=Restaurează FastFlag-urile originale ale Sober
Name[es]=Restaurar las FastFlags originales de Sober
Name[pt]=Repor as FastFlags originais do Sober
Name[pt_BR]=Restaurar as FastFlags originais do Sober
Name[fr]=Restaurer les FastFlags d'origine de Sober
Exec="$BIN/secretblox" --restore

[Desktop Action uninstall]
Name=Uninstall SecretBlox
Name[it]=Disinstalla SecretBlox
Name[ro]=Dezinstalează SecretBlox
Name[es]=Desinstalar SecretBlox
Name[pt]=Desinstalar o SecretBlox
Name[fr]=Désinstaller SecretBlox
Exec=sh "$SHARE/secretblox/uninstall.sh"
DESK

cat > "$AUTO/secretblox.desktop" <<DESK
[Desktop Entry]
Type=Application
Name=SecretBlox
Comment=Motion blur and optimization for Roblox (Sober)
Comment[it]=Motion blur e ottimizzazione per Roblox (Sober)
Exec="$BIN/secretblox"
Icon=secretblox
X-KDE-autostart-phase=2
NoDisplay=true
DESK

"$BIN/secretblox" --install-layer || true
command -v kbuildsycoca6 >/dev/null 2>&1 && kbuildsycoca6 >/dev/null 2>&1 || true
command -v kbuildsycoca5 >/dev/null 2>&1 && kbuildsycoca5 >/dev/null 2>&1 || true
nohup "$BIN/secretblox" >/dev/null 2>&1 &
echo
say "Fatto! SecretBlox è attivo e partirà da solo a ogni accesso." "Done! SecretBlox is running and will start by itself every time you log in."
say "Chiudi Sober se è aperto e riaprilo: il motion blur lavora dentro Sober, niente da scegliere." \
    "Close Sober if it is open and start it again: the motion blur works inside Sober, nothing to choose."
say "Nel menu delle applicazioni trovi 'SecretBlox' (clic = accendi/spegni) e, col tasto destro, profili e altre opzioni." \
    "In the application menu you will find 'SecretBlox' (click = on/off); right-click it for profiles and more."
