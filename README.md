<p align="center">
  <img src="docs/icon.png" width="160" alt="SecretBlox">
</p>

<h1 align="center">SecretBlox <sup>alpha</sup></h1>

<p align="center"><b>Alpha (1.12):</b> it works, but it is still being tested. <b>The motion blur is a beta</b> and is off until you turn it on: with a low frame rate it can glitch the picture, so <b>at least 120 FPS</b> is recommended. On Windows and Mac it is drawn one picture late: below about 110 FPS the trail gets shorter by itself, and under 50 FPS it fades out.</p>

<p align="center">
  Launcher, server picker, motion blur (beta) and automatic optimization for Roblox: Windows, Mac, Linux and Android.<br>
  <b>English</b> · <a href="README.it.md">Italiano</a>
</p>

<p align="center">
  <a href="https://github.com/SecretOfEternity/SecretBlox/releases/latest/download/SecretBlox-Setup.exe"><b>⬇ Windows</b></a> ·
  <a href="https://github.com/SecretOfEternity/SecretBlox/releases/latest/download/SecretBlox-Mac.zip"><b>⬇ Mac</b></a> ·
  <a href="https://github.com/SecretOfEternity/SecretBlox/releases/latest/download/SecretBlox-Linux.zip"><b>⬇ Linux</b></a> ·
  <a href="https://github.com/SecretOfEternity/SecretBlox/releases/latest/download/SecretBlox-Android.apk"><b>⬇ Android</b></a><br>
  <a href="CHANGELOG.md">What's new: every version, from 1.0</a>
</p>

---

## What it does

- **In-game motion blur (beta)**: when you move or turn the camera, whatever moves is blurred along its own direction of motion. The HUD, chat and anything standing still stay sharp, and so do rain, particles and effects that move on their own. Fences, brick walls, grass, smoke and sparks no longer tear into blocks: the camera's overall motion guides the estimate. Once turned on, it starts by itself when you play.
- **Roblox optimization** (Windows and Linux): it looks at your PC and picks the right profile, from *Max quality* (sharper textures, no FPS cost) to *Max performance* for weak PCs. It only uses FastFlags allowed by Roblox, so there is no ban risk, and it always makes a copy before changing anything. "Restore originals" puts everything back.
- **More optimization choices** (Windows and Linux, since 1.9): on top of the profile you can choose graphics detail, textures, anti-aliasing, grass, detail distance, simpler lighting, plain sky, graphics engine and, on Windows, Roblox's frame rate limit and the fast graphics card on laptops with two.
- **Automatic updates** (since 1.9): SecretBlox tells you when a new version is out, and what is new in it (since 1.11 it checks every half hour and whenever you open it). On Windows one click installs it and keeps your settings; on Linux it is one entry in the menu; on Mac the menu opens the new download.
- **Launcher** (Windows since 1.10, Mac, Linux and Android since 1.11): the last games you played, with their icons from Roblox. One click plays again, "Last server" takes you back to the server you were in, and the list of public servers (players, average ping, FPS) lets you pick one. It reads Roblox's own logs (on Android you add games with their link, or "Share" them from Roblox) and Roblox's public web pages: it never logs in or touches your account.
- **Three looks** (since 1.12): *Galaxy*, a still galaxy picture behind the window with dark panels; *Classic*, the window as it was before; *Classic (dark)*, the same in dark colours. Choose it in General, under Look.
- **Update log** (since 1.11.3): every version from 1.0 is inside SecretBlox ("What's new") and in [CHANGELOG.md](CHANGELOG.md).
- **9 languages**: Italian, English, Romanian, Spanish (Spain and Mexico), Portuguese (Portugal and Brazil), French (France and Canada). It follows your system's language, and you can change it in the settings.

| | Windows | Mac | Linux | Android |
|---|---|---|---|---|
| Launcher and servers | ✅ | ✅ | ✅ | ✅ |
| Motion blur (beta) | ✅ | ✅ | ✅ (inside Sober, any desktop) | — |
| Optimization | ✅ | — | ✅ | ✅ (with root) |
| Settings window | ✅ | ✅ | ✅ (Qt 6) | ✅ (the app) |
| Works with | Roblox (also from the Microsoft Store), Froststrap, Bloxstrap, Fishstrap, Voidstrap | Roblox, AppleBlox | Sober | the Roblox app |

## Windows

1. Download **[SecretBlox-Setup.exe](https://github.com/SecretOfEternity/SecretBlox/releases/latest/download/SecretBlox-Setup.exe)** and open it.
2. If "Windows protected your PC" appears, click **More info → Run anyway** (this happens with programs without a paid signature).
3. Choose the language and follow the setup. No administrator rights needed.

SecretBlox stays next to the clock: click its icon for the settings (blur strength, profile, language, start with Windows), right-click for the menu. **Ctrl+Alt+B** turns the blur on and off. The settings are one window: motion blur, general and updates on the left, the whole Roblox optimization (profile and every choice) on the right. When a new version is out, an **Update** button appears there. If you use Froststrap or Bloxstrap, a profile applies the next time Roblox starts.

## Mac

1. Download **[SecretBlox-Mac.zip](https://github.com/SecretOfEternity/SecretBlox/releases/latest/download/SecretBlox-Mac.zip)**, open it and drag **SecretBlox.app** into Applications.
2. The first time, the Mac blocks it because it is not signed by Apple: go to **System Settings → Privacy & Security** and click **Open Anyway**.
   If it says the app is damaged, type `xattr -cr /Applications/SecretBlox.app` in Terminal and open it again.
3. Allow **Screen Recording**: SecretBlox needs it to see Roblox's window. It records and sends nothing.

SecretBlox lives in the menu bar at the top right and starts by itself at login; **Open SecretBlox** in its menu opens the window with your last games, servers, motion blur and updates. Needs macOS 13 or newer.

## Linux (Sober)

1. Download **[SecretBlox-Linux.zip](https://github.com/SecretOfEternity/SecretBlox/releases/latest/download/SecretBlox-Linux.zip)** and extract it.
2. Open a terminal in the folder and type `sh install.sh`. No password needed.
3. Restart Sober if it was open. Nothing else to choose: the blur is computed inside Sober's own frames (a Vulkan layer, like MangoHud), so there is no delay and nothing on top of the game.

In the application menu you will find **SecretBlox**: it opens the window (last games, servers, motion blur, Sober optimization, updates; it needs Qt 6, which KDE already has). Right-click it to turn the blur on or off, for profiles, update, restore and uninstall. Extra options: `secretblox --set name=value` (for example `grass=3`). All the details are in `README.txt` (English) and `LEGGIMI.txt` (Italian).

## Android

1. On the phone, download **[SecretBlox-Android.apk](https://github.com/SecretOfEternity/SecretBlox/releases/latest/download/SecretBlox-Android.apk)** and open it; allow installing from your browser when Android asks.
2. Add your games: paste a game's Roblox link (or its number), or in the Roblox app use **Share** and pick SecretBlox.
3. Tap a game, then **Play**, or tap a server in the list to join that one.

From 1.11.3 the app is signed with SecretBlox's own key, so new versions install over the old one. If you installed 1.11, 1.11.1 or 1.11.2, uninstall it once before installing 1.11.3 (press "Restore originals" first if you used the root optimization).

With root (Magisk or KernelSU) SecretBlox also optimizes Roblox on the phone, with the same profiles and choices as on the computers: only FastFlags allowed by Roblox, and "Restore originals" puts back every value it changed. "FPS limit (test)" writes 90, 120 or 144 FPS into Roblox's own settings (the setting the PC menu has): Roblox on the phone may ignore it and stay at 60. Without root Android lets no app change Roblox. There is no motion blur on Android: it would have to record the screen and draw over the game a picture late at 60 FPS.

---

## For those who want to read the code

| Folder | What's inside |
|---|---|
| `windows/` | C++ with Direct3D 11 and Desktop Duplication, plus the NSIS installer |
| `mac/` | Swift with ScreenCaptureKit and Metal |
| `linux/` | C++: the Vulkan layer that blurs inside Sober (`vklayer.cpp`, compute shaders in `shaders/`), the program that installs it, sets it and optimizes Sober (`secretblox.cpp`), and an optional overlay mode with PipeWire and layer-shell |

The motion is estimated the same way everywhere: block matching on a small grey-scale pyramid, coarse to fine with sub-pixel precision, cleaned and steadied over time; then each moving pixel is blurred along its own motion. Every change on `main` is built and tested by GitHub Actions for all three systems (the Linux layer is tested on a virtual GPU, the Mac shaders on a GitHub Mac), and the ready files go to the [Releases](https://github.com/SecretOfEternity/SecretBlox/releases/latest) page.
