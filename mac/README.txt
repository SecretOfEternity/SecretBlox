SecretBlox for Mac
==================
In-game motion blur for Roblox, also when you open it with AppleBlox.
Needs macOS 13 Ventura or newer (Apple Silicon or Intel Mac).
(Italiano: vedi LEGGIMI.txt)

INSTALLING
1. Drag SecretBlox.app into the Applications folder.
2. Double-click it. The Mac will say it cannot verify the developer
   (SecretBlox is not signed through Apple's paid program, this is normal):
   - click Done / OK;
   - open System Settings -> Privacy & Security;
   - at the bottom you will find "SecretBlox was blocked": click "Open Anyway" and confirm.
   If it says the app "is damaged" instead, open Terminal and type:
       xattr -cr /Applications/SecretBlox.app
   then open it again.
3. SecretBlox asks for the "Screen Recording" permission: it needs it to see
   Roblox's window and blur it while you move (it records and sends nothing).
   In Privacy & Security -> Screen Recording (or "Screen & System Audio
   Recording") turn on SecretBlox, then quit and reopen SecretBlox if the Mac asks.

HOW TO USE IT
SecretBlox lives in the menu bar at the top right (the icon with the galaxy S)
and starts by itself every time you log in. When Roblox is in front the motion
blur turns on by itself; the HUD, chat and still parts stay sharp.
From the menu: on/off (Cmd+B with the menu open), trail strength, open at
login, language, log and quit.

PROBLEMS
- No blur: check the Screen Recording permission (see above).
- The log is in ~/Library/Logs/SecretBlox.log (menu -> "Open the log").
