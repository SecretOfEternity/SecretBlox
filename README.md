<p align="center">
  <img src="docs/icon.png" width="160" alt="SecretBlox">
</p>

<h1 align="center">SecretBlox</h1>

<p align="center">
  Motion blur vero per Roblox e ottimizzazione automatica, per Windows, Mac e Linux.
</p>

<p align="center">
  <a href="https://github.com/SecretOfEternity/SecretBlox/releases/latest/download/SecretBlox-Setup.exe"><b>⬇ Windows</b></a> ·
  <a href="https://github.com/SecretOfEternity/SecretBlox/releases/latest/download/SecretBlox-Mac.zip"><b>⬇ Mac</b></a> ·
  <a href="https://github.com/SecretOfEternity/SecretBlox/releases/latest/download/SecretBlox-Linux.zip"><b>⬇ Linux</b></a>
</p>

---

## Cosa fa

- **Motion blur in gioco**: quando ti muovi o giri la telecamera, quello che si muove viene sfocato nella direzione del movimento. HUD, chat e personaggio fermi restano nitidi. Si accende da solo quando Roblox è in primo piano.
- **Ottimizzazione di Roblox** (Windows e Linux): guarda il tuo PC e sceglie da solo il profilo giusto, da *Qualità massima* a *Prestazioni massime* per i PC deboli, così hai FPS alti. Usa solo FastFlag permesse da Roblox, quindi non rischi ban, e prima di cambiare qualcosa fa sempre una copia. Con "Ripristina originali" torna tutto com'era.
- **Non tocca il gioco**: niente iniezioni, niente mod dentro Roblox.

| | Windows | Mac | Linux |
|---|---|---|---|
| Motion blur | ✅ | ✅ | ✅ (KDE Plasma, Wayland) |
| Ottimizzazione | ✅ | — | ✅ |
| Compatibile con | Roblox, Froststrap, Bloxstrap, Fishstrap, Voidstrap | Roblox, AppleBlox | Sober |
| Parte da solo all'accensione | ✅ | ✅ | ✅ |

## Windows

1. Scarica **[SecretBlox-Setup.exe](https://github.com/SecretOfEternity/SecretBlox/releases/latest/download/SecretBlox-Setup.exe)** e aprilo.
2. Se compare "Windows ha protetto il PC", premi **Ulteriori informazioni → Esegui comunque** (succede con i programmi senza firma a pagamento).
3. Segui l'installazione. Non servono permessi da amministratore.

SecretBlox resta vicino all'orologio: clic sull'icona per le impostazioni (intensità del blur, profilo, avvio automatico), tasto destro per il menu. Se usi Froststrap o Bloxstrap, il profilo vale dal prossimo avvio di Roblox.

## Mac

1. Scarica **[SecretBlox-Mac.zip](https://github.com/SecretOfEternity/SecretBlox/releases/latest/download/SecretBlox-Mac.zip)**, aprilo e trascina **SecretBlox.app** in Applicazioni.
2. Al primo avvio il Mac la blocca perché non è firmata da Apple: vai in **Impostazioni di Sistema → Privacy e sicurezza** e premi **Apri comunque**.
   Se dice che l'app è danneggiata, nel Terminale scrivi `xattr -cr /Applications/SecretBlox.app` e riaprila.
3. Concedi il permesso **Registrazione schermo**: serve per vedere la finestra di Roblox, non registra e non invia niente.

SecretBlox vive nella barra dei menu in alto a destra e parte da solo a ogni accesso. Serve macOS 13 o più recente.

## Linux (Sober su KDE Plasma)

1. Scarica **[SecretBlox-Linux.zip](https://github.com/SecretOfEternity/SecretBlox/releases/latest/download/SecretBlox-Linux.zip)** ed estrailo.
2. Apri un terminale nella cartella e scrivi `sh install.sh`. Non serve la password.
3. La prima volta che apri Sober, KDE chiede quale finestra condividere: scegli **Sober** e spunta l'opzione per ricordare la scelta.

Nel menu delle applicazioni trovi **SecretBlox**: un clic accende o spegne il blur, il tasto destro apre profili, ripristino e disinstallazione. Tutti i dettagli sono nel file `LEGGIMI.txt`.

---

## Per chi vuole guardare il codice

| Cartella | Cosa c'è |
|---|---|
| `windows/` | C++ con Direct3D 11 e Desktop Duplication, più l'installer NSIS |
| `mac/` | Swift con ScreenCaptureKit e Metal |
| `linux/` | C++ con PipeWire, xdg-desktop-portal, layer-shell di Wayland e OpenGL, più lo script KWin |

Ogni modifica su `main` viene compilata da GitHub Actions per tutti e tre i sistemi, e i file pronti finiscono nella pagina [Releases](https://github.com/SecretOfEternity/SecretBlox/releases/latest).
