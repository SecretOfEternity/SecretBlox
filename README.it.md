<p align="center">
  <img src="docs/icon.png" width="160" alt="SecretBlox">
</p>

<h1 align="center">SecretBlox <sup>alpha</sup></h1>

<p align="center"><b>Alpha (1.10):</b> funziona, ma è ancora in prova e può mostrare dei glitch. Su Windows e Mac, sui PC poco potenti (giochi sotto i 50 FPS circa), il blur si abbassa da solo, perché viene disegnato con un fotogramma di ritardo e mostrerebbe una seconda copia spostata della scena.</p>

<p align="center">
  Motion blur vero per Roblox e ottimizzazione automatica, per Windows, Mac e Linux.<br>
  <a href="README.md">English</a> · <b>Italiano</b>
</p>

<p align="center">
  <a href="https://github.com/SecretOfEternity/SecretBlox/releases/latest/download/SecretBlox-Setup.exe"><b>⬇ Windows</b></a> ·
  <a href="https://github.com/SecretOfEternity/SecretBlox/releases/latest/download/SecretBlox-Mac.zip"><b>⬇ Mac</b></a> ·
  <a href="https://github.com/SecretOfEternity/SecretBlox/releases/latest/download/SecretBlox-Linux.zip"><b>⬇ Linux</b></a>
</p>

---

## Cosa fa

- **Motion blur in gioco**: quando ti muovi o giri la telecamera, quello che si muove viene sfocato nella sua direzione di movimento. HUD, chat e tutto ciò che sta fermo restano nitidi, e anche pioggia, particelle ed effetti che si muovono per conto loro. Recinzioni, muri di mattoni, erba, fumo e scintille non si spezzano più a blocchi: il movimento complessivo della telecamera guida la stima. Si accende da solo quando giochi.
- **Ottimizzazione di Roblox** (Windows e Linux): guarda il tuo PC e sceglie il profilo giusto, da *Qualità massima* (texture più nitide, senza perdere FPS) a *Prestazioni massime* per i PC deboli. Usa solo FastFlag permesse da Roblox, quindi non rischi ban, e prima di cambiare qualcosa fa sempre una copia. Con "Ripristina originali" torna tutto com'era.
- **Più scelte di ottimizzazione** (Windows e Linux, dalla 1.9): oltre al profilo puoi scegliere dettaglio grafico, texture, anti-aliasing, erba, distanza dei dettagli, luci più semplici, cielo semplice, motore grafico e, su Windows, il limite di FPS di Roblox e la scheda video veloce sui portatili che ne hanno due.
- **Aggiornamenti automatici** (dalla 1.9): SecretBlox ti avvisa quando esce una nuova versione. Su Windows la installi con un clic e le tue impostazioni restano; su Linux è una voce del menu; su Mac il menu apre il nuovo download.
- **Launcher** (Windows, dalla 1.10): gli ultimi giochi a cui hai giocato, con le loro icone prese da Roblox. Con un clic ci rientri, "Ultimo server" ti riporta nel server dov'eri, e la lista dei server pubblici (giocatori, ping medio, FPS) ti fa scegliere dove entrare. Legge i diari di Roblox e le pagine pubbliche di Roblox: non fa mai il login e non tocca il tuo account.
- **9 lingue**: italiano, inglese, rumeno, spagnolo (Spagna e Messico), portoghese (Portogallo e Brasile), francese (Francia e Canada). Segue la lingua del sistema, e la puoi cambiare nelle impostazioni.

| | Windows | Mac | Linux |
|---|---|---|---|
| Motion blur | ✅ | ✅ | ✅ (dentro Sober, qualsiasi desktop) |
| Ottimizzazione | ✅ | — | ✅ |
| Compatibile con | Roblox (anche dal Microsoft Store), Froststrap, Bloxstrap, Fishstrap, Voidstrap | Roblox, AppleBlox | Sober |
| Parte da solo all'accensione | ✅ | ✅ | ✅ |

## Windows

1. Scarica **[SecretBlox-Setup.exe](https://github.com/SecretOfEternity/SecretBlox/releases/latest/download/SecretBlox-Setup.exe)** e aprilo.
2. Se compare "Windows ha protetto il PC", premi **Ulteriori informazioni → Esegui comunque** (succede con i programmi senza firma a pagamento).
3. Scegli la lingua e segui l'installazione. Non servono permessi da amministratore.

SecretBlox resta vicino all'orologio: clic sull'icona per le impostazioni (intensità del blur, profilo, lingua, avvio con Windows), tasto destro per il menu. **Ctrl+Alt+B** accende e spegne il blur. Le impostazioni sono un'unica finestra: a sinistra motion blur, generale e aggiornamenti, a destra tutta l'ottimizzazione di Roblox (profilo e ogni scelta). Quando esce una nuova versione, lì compare il pulsante **Aggiorna**. Se usi Froststrap o Bloxstrap, il profilo vale dal prossimo avvio di Roblox.

## Mac

1. Scarica **[SecretBlox-Mac.zip](https://github.com/SecretOfEternity/SecretBlox/releases/latest/download/SecretBlox-Mac.zip)**, aprilo e trascina **SecretBlox.app** in Applicazioni.
2. Al primo avvio il Mac la blocca perché non è firmata da Apple: vai in **Impostazioni di Sistema → Privacy e sicurezza** e premi **Apri comunque**.
   Se dice che l'app è danneggiata, nel Terminale scrivi `xattr -cr /Applications/SecretBlox.app` e riaprila.
3. Concedi il permesso **Registrazione schermo**: serve per vedere la finestra di Roblox, non registra e non invia niente.

SecretBlox vive nella barra dei menu in alto a destra e parte da solo a ogni accesso. Serve macOS 13 o più recente.

## Linux (Sober)

1. Scarica **[SecretBlox-Linux.zip](https://github.com/SecretOfEternity/SecretBlox/releases/latest/download/SecretBlox-Linux.zip)** ed estrailo.
2. Apri un terminale nella cartella e scrivi `sh install.sh`. Non serve la password.
3. Se Sober era aperto, riaprilo. Non c'è altro da scegliere: il blur viene calcolato dentro le immagini di Sober (un livello Vulkan, come MangoHud), quindi niente ritardo e niente sopra il gioco.

Nel menu delle applicazioni trovi **SecretBlox**: un clic accende o spegne il blur, il tasto destro apre profili, aggiornamento, ripristino e disinstallazione. Opzioni in più: `secretblox --set nome=valore` (per esempio `grass=3`). Tutti i dettagli sono in `LEGGIMI.txt` (italiano) e `README.txt` (inglese).

---

## Per chi vuole guardare il codice

| Cartella | Cosa c'è |
|---|---|
| `windows/` | C++ con Direct3D 11 e Desktop Duplication, più l'installer NSIS |
| `mac/` | Swift con ScreenCaptureKit e Metal |
| `linux/` | C++: il livello Vulkan che sfoca dentro Sober (`vklayer.cpp`, shader di calcolo in `shaders/`), il programma che lo installa, lo regola e ottimizza Sober (`secretblox.cpp`), e una modalità opzionale a finestra sovrapposta con PipeWire e layer-shell |

Il movimento si stima allo stesso modo ovunque: confronto a blocchi su una piccola piramide in scala di grigi, dal grossolano al fine con precisione sotto il pixel, ripulito e stabilizzato nel tempo; poi ogni pixel che si muove viene sfocato lungo il proprio movimento. Ogni modifica su `main` viene compilata e provata da GitHub Actions per tutti e tre i sistemi (il livello Linux su una GPU virtuale, gli shader Mac su un Mac di GitHub), e i file pronti finiscono nella pagina [Releases](https://github.com/SecretOfEternity/SecretBlox/releases/latest).
