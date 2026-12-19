SecretBlox for Linux
====================
In-game motion blur and automatic optimization for Roblox with Sober.
(Italiano: vedi LEGGIMI.txt)

WHAT YOU NEED
- Sober from Flathub (org.vinegarhq.Sober), using Vulkan (its normal setting)
- A distribution from 2021 or newer (CachyOS, Arch, Fedora, Kubuntu, Mint, openSUSE, Debian 12...)
- Any desktop: KDE Plasma, GNOME and the others all work


INSTALLING (once)
1. Extract the SecretBlox-Linux folder anywhere, for example in Downloads.
2. Open a terminal in that folder (in Dolphin: right-click the empty space ->
   "Open Terminal Here").
3. Type:   sh install.sh
   and press Enter. No password needed: it installs for your user only.
4. If Sober is open, close it and start it again.

That's it. The motion blur works INSIDE Sober: every frame is blurred before it
reaches the screen, so there is no delay, no window on top of the game and no
permission to give. SecretBlox starts by itself every time you log in.
If the ready-made program does not run on your distribution, install.sh tries to
build it; if packages are missing, they are listed in sorgente/build.sh.


HOW TO USE IT
In the application menu there is "SecretBlox":
- click                  = turns the motion blur on or off (even while playing)
- right-click the icon   = profiles, restore, "What SecretBlox is doing" and uninstall
Every command answers with a notification.

Keyboard shortcut (recommended, on KDE):
System Settings -> Keyboard -> Shortcuts -> "Add New" -> "Application" ->
choose SecretBlox -> assign for example Meta+B.

From the terminal:
  secretblox --toggle        motion blur on/off
  secretblox --amount 150    trail length (25 to 400, normal 200)
  secretblox --profile max   max quality          (also: balanced, performance, auto, none)
  secretblox --status        what it is doing
  secretblox --restore       puts Sober's original FastFlags back
  secretblox --language it   Italian texts        (en = English, auto = like the system)
(if the terminal cannot find the command, use ~/.local/bin/secretblox)


SOBER OPTIMIZATION
SecretBlox looks at the graphics card and picks the profile by itself (Automatic):
- Max quality       for strong graphics cards: textures at maximum, without
                    touching the things that cost FPS
- Balanced          for mid-range ones: no forced MSAA, medium detail distances
- Max performance   for weak PCs and laptops: low, steady graphics, high FPS
It only uses FastFlags allowed by Roblox, so there is no ban risk, and it keeps any
other flags you already set in Sober. Before changing anything it makes a copy of
config.json (config.json.secretblox.bak). A profile applies the next time Sober
starts. "Leave Sober alone" (--profile none) does not touch Sober at all.
Note: on a strong PC that already runs at maximum, FPS will not go up: in 2025
Roblox blocked the flags that unlocked more FPS. For more FPS choose
"Max performance" (simpler graphics).


UNINSTALLING
Application menu -> right-click SecretBlox -> "Uninstall SecretBlox",
or from the terminal:  sh ~/.local/share/secretblox/uninstall.sh
It also puts Sober's original FastFlags back. Then restart Sober.


IF SOMETHING IS WRONG
- "secretblox --status" tells you what is happening.
- No motion blur and Sober uses OpenGL ("use_opengl": true in Sober's config):
  the blur works with Vulkan. Remove that line, or use the old overlay mode
  (KDE Plasma only):  secretblox --mode overlay   (back:  secretblox --mode vulkan)
- The motion blur's log is in
  ~/.var/app/org.vinegarhq.Sober/data/secretblox/layer.log
  and the program's in ~/.config/secretblox/secretblox.log
  (send them to whoever gave you SecretBlox if there is a problem).
