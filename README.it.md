<p align="center">
  <img src="docs/icon.png" width="160" alt="SecretBlox">
</p>

<h1 align="center">SecretBlox <sup>alpha</sup></h1>

<p align="center"><b>Alpha (1.12):</b> funziona, ma è ancora in prova. <b>Il motion blur è in beta</b> ed è spento finché non lo accendi tu: con pochi FPS può dare problemi visivi, quindi si consigliano <b>almeno 120 FPS</b>. Su Windows e Mac viene disegnato con un fotogramma di ritardo: sotto i 110 FPS circa la scia si accorcia da sola, e sotto i 50 sparisce.</p>

<p align="center">
  Launcher, scelta dei server, motion blur (beta) e ottimizzazione automatica per Roblox: Windows, Mac, Linux e Android.<br>
  <a href="README.md">English</a> · <b>Italiano</b>
</p>

<p align="center">
  <a href="https://github.com/SecretOfEternity/SecretBlox/releases/latest/download/SecretBlox-Setup.exe"><b>⬇ Windows</b></a> ·
  <a href="https://github.com/SecretOfEternity/SecretBlox/releases/latest/download/SecretBlox-Mac.zip"><b>⬇ Mac</b></a> ·
  <a href="https://github.com/SecretOfEternity/SecretBlox/releases/latest/download/SecretBlox-Linux.zip"><b>⬇ Linux</b></a> ·
  <a href="https://github.com/SecretOfEternity/SecretBlox/releases/latest/download/SecretBlox-Android.apk"><b>⬇ Android</b></a><br>
  <a href="CHANGELOG.it.md">Novità: tutte le versioni, dalla 1.0</a>
</p>

---

## Cosa fa

- **Motion blur in gioco (beta)**: quando ti muovi o giri la telecamera, quello che si muove viene sfocato nella sua direzione di movimento. HUD, chat e tutto ciò che sta fermo restano nitidi, e anche pioggia, particelle ed effetti che si muovono per conto loro. Recinzioni, muri di mattoni, erba, fumo e scintille non si spezzano più a blocchi: il movimento complessivo della telecamera guida la stima. Una volta acceso, parte da solo quando giochi.
- **Ottimizzazione di Roblox** (Windows e Linux): guarda il tuo PC e sceglie il profilo giusto, da *Qualità massima* (texture più nitide, senza perdere FPS) a *Prestazioni massime* per i PC deboli. Usa solo FastFlag permesse da Roblox, quindi non rischi ban, e prima di cambiare qualcosa fa sempre una copia. Con "Ripristina originali" torna tutto com'era.
- **Più scelte di ottimizzazione** (Windows e Linux, dalla 1.9): oltre al profilo puoi scegliere dettaglio grafico, texture, anti-aliasing, erba, distanza dei dettagli, luci più semplici, cielo semplice, motore grafico e, su Windows, il limite di FPS di Roblox e la scheda video veloce sui portatili che ne hanno due.
- **Aggiornamenti automatici** (dalla 1.9): SecretBlox ti avvisa quando esce una nuova versione e ti dice cosa c'è di nuovo (dalla 1.11 controlla ogni mezz'ora e ogni volta che lo apri). Su Windows la installi con un clic e le tue impostazioni restano; su Linux è una voce del menu; su Mac il menu apre il nuovo download.
- **Launcher** (Windows dalla 1.10, Mac, Linux e Android dalla 1.11): gli ultimi giochi a cui hai giocato, con le loro icone prese da Roblox. Con un clic ci rientri, "Ultimo server" ti riporta nel server dov'eri, e la lista dei server pubblici (giocatori, ping medio, FPS) ti fa scegliere dove entrare. Legge i diari di Roblox (su Android i giochi li aggiungi col loro link, o con "Condividi" da Roblox) e le pagine pubbliche di Roblox: non fa mai il login e non tocca il tuo account.
- **Tre aspetti** (dalla 1.12): *Galassia*, uno sfondo galattico fisso dietro la finestra con pannelli scuri; *Classico*, la finestra com'era prima; *Classico (scuro)*, la stessa con i colori scuri. Si sceglie in Generale, alla voce Aspetto.
- **Cronologia degli aggiornamenti** (dalla 1.11.3): tutte le versioni dalla 1.0 sono dentro SecretBlox ("Novità") e in [CHANGELOG.it.md](CHANGELOG.it.md).
- **9 lingue**: italiano, inglese, rumeno, spagnolo (Spagna e Messico), portoghese (Portogallo e Brasile), francese (Francia e Canada). Segue la lingua del sistema, e la puoi cambiare nelle impostazioni.

| | Windows | Mac | Linux | Android |
|---|---|---|---|---|
| Launcher e server | ✅ | ✅ | ✅ | ✅ |
| Motion blur (beta) | ✅ | ✅ | ✅ (dentro Sober, qualsiasi desktop) | — |
| Ottimizzazione | ✅ | — | ✅ | ✅ (con root) |
| Finestra delle impostazioni | ✅ | ✅ | ✅ (Qt 6) | ✅ (l'app) |
| Compatibile con | Roblox (anche dal Microsoft Store), Froststrap, Bloxstrap, Fishstrap, Voidstrap | Roblox, AppleBlox | Sober | l'app di Roblox |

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

SecretBlox vive nella barra dei menu in alto a destra e parte da solo a ogni accesso; **Apri SecretBlox** nel suo menu apre la finestra con gli ultimi giochi, i server, il motion blur e gli aggiornamenti. Serve macOS 13 o più recente.

## Linux (Sober)

1. Scarica **[SecretBlox-Linux.zip](https://github.com/SecretOfEternity/SecretBlox/releases/latest/download/SecretBlox-Linux.zip)** ed estrailo.
2. Apri un terminale nella cartella e scrivi `sh install.sh`. Non serve la password.
3. Se Sober era aperto, riaprilo. Non c'è altro da scegliere: il blur viene calcolato dentro le immagini di Sober (un livello Vulkan, come MangoHud), quindi niente ritardo e niente sopra il gioco.

Nel menu delle applicazioni trovi **SecretBlox**: apre la finestra (ultimi giochi, server, motion blur, ottimizzazione di Sober, aggiornamenti; serve Qt 6, che su KDE c'è già). Col tasto destro accendi o spegni il blur, e trovi profili, aggiornamento, ripristino e disinstallazione. Opzioni in più: `secretblox --set nome=valore` (per esempio `grass=3`). Tutti i dettagli sono in `LEGGIMI.txt` (italiano) e `README.txt` (inglese).

## Android

1. Dal telefono scarica **[SecretBlox-Android.apk](https://github.com/SecretOfEternity/SecretBlox/releases/latest/download/SecretBlox-Android.apk)** e aprilo; quando Android lo chiede, permetti l'installazione dal browser.
2. Aggiungi i tuoi giochi: incolla il link di Roblox del gioco (o il suo numero), oppure nell'app di Roblox usa **Condividi** e scegli SecretBlox.
3. Tocca un gioco e poi **Gioca**, oppure tocca un server nella lista per entrare proprio in quello.

Dalla 1.11.3 l'app è firmata con la chiave di SecretBlox, così le nuove versioni si installano sopra la vecchia. Se avevi installato la 1.11, 1.11.1 o 1.11.2, disinstallala una volta prima di installare la 1.11.3 (se hai usato l'ottimizzazione col root, premi prima "Ripristina originali").

Con il root (Magisk o KernelSU) SecretBlox ottimizza anche Roblox sul telefono, con gli stessi profili e scelte dei computer: solo FastFlag permesse da Roblox, e "Ripristina originali" rimette ogni valore che ha cambiato. "Limite FPS (prova)" scrive 90, 120 o 144 FPS nelle impostazioni di Roblox stesse (l'impostazione che c'è nel menu su PC): Roblox sul telefono potrebbe ignorarlo e restare a 60. Senza root Android non lascia cambiare Roblox a nessuna app. Su Android non c'è il motion blur: dovrebbe registrare lo schermo e disegnare sopra il gioco con un fotogramma di ritardo a 60 FPS.

---

## Per chi vuole guardare il codice

| Cartella | Cosa c'è |
|---|---|
| `windows/` | C++ con Direct3D 11 e Desktop Duplication, più l'installer NSIS |
| `mac/` | Swift con ScreenCaptureKit e Metal |
| `linux/` | C++: il livello Vulkan che sfoca dentro Sober (`vklayer.cpp`, shader di calcolo in `shaders/`), il programma che lo installa, lo regola e ottimizza Sober (`secretblox.cpp`), e una modalità opzionale a finestra sovrapposta con PipeWire e layer-shell |

Il movimento si stima allo stesso modo ovunque: confronto a blocchi su una piccola piramide in scala di grigi, dal grossolano al fine con precisione sotto il pixel, ripulito e stabilizzato nel tempo; poi ogni pixel che si muove viene sfocato lungo il proprio movimento. Ogni modifica su `main` viene compilata e provata da GitHub Actions per tutti e tre i sistemi (il livello Linux su una GPU virtuale, gli shader Mac su un Mac di GitHub), e i file pronti finiscono nella pagina [Releases](https://github.com/SecretOfEternity/SecretBlox/releases/latest).
