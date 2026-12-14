Split screen with Nucleus Co-op (experimental, Windows): 2 to 4 players on this PC, one game each
==============================================================================================

Nucleus Co-op is for 0.13.x kits. On 0.14.0 use Start Squadala Local Co-op.bat (no Nucleus needed): its
setup window has "One monitor each" for two monitors, chosen before the games open. Nucleus stays experimental.

OoTCoop.js in this folder is the Nucleus Co-op handler for Squadala!. Each player runs a full game:
about 10 GB of RAM per player and a strong graphics card. Build the co-op game first (Start Squadala.bat).

Once:
1. Download NucleusApp.zip (2.4.2 or later) from
   https://github.com/SplitScreen-Me/splitscreenme-nucleus/releases and unzip it to a short folder,
   for example C:\Nucleus.
2. Copy OoTCoop.js from this folder into C:\Nucleus\handlers. Later builds and Update.bat replace it with the kit's handler by themselves.
3. Start C:\Nucleus\NucleusCoop.exe and click the + button (Add game). Not the handler hub: this
   handler is not on it. Pick the longshot.exe of this kit's co-op game: hookshot\game\longshot.exe
   in this kit, or the folder that hookshot\game-folder.txt names. Nucleus lists it as
   "OoT Co-op (Longshot)".

Each time:
4. Plug in the controllers, start Nucleus and click "OoT Co-op (Longshot)".
5. Drag each controller (and the keyboard, for a keyboard player) onto a part of the screen and give
   each player a name.
6. This PC: keep "Host on this PC", or choose "Join a game on this network" when another PC on
   your network hosts. Nucleus keeps the choice in a saved profile.
7. Press Play. The first time, Windows asks to let Nucleus make changes (the links to the game's
   files); later starts do not ask. The games start about 15 seconds apart and join by themselves:
   the players on this PC need nothing else.
8. Host on this PC, friends on other PCs: the window "Squadala server" shows an invite code after a
   few seconds and copies it to the clipboard (Alt+Tab to it). Send it to your friends in DMs only.
   Each friend opens Join in the Multiplayer tab of their own game, pastes it and chooses Join. The
   first time, Windows may ask to let coop_server.exe through its firewall: allow it.
   Join a game on this network: no server starts here. Each game joins the first game hosted on
   your network (join_lan_host = <host's name> in coop-options.ini picks one). With none after
   60 seconds, pick one under Browse games.
9. To stop, end the session in Nucleus: it closes the games and the server.

"Access is denied" (Nucleus says "failed setting up the handler ... Win32Exception ... Access is
denied", or the handler's own message names these steps): Windows refused a link or the game's start.
Nucleus needs one of these:
1. Your antivirus may block Nucleus's own helper utils\StartGame.exe, which makes the links (also
   when Nucleus runs as administrator). Restore it from the antivirus's quarantine (Windows Security >
   Virus & threat protection > Protection history) and add the Nucleus folder and the kit folder to
   the antivirus's exclusions.
2. Run NucleusCoop.exe as administrator.
3. Windows Security > Virus & threat protection > Ransomware protection: allow NucleusCoop.exe and
   longshot.exe, or turn Controlled folder access off.
4. Keep the kit and Nucleus on the same NTFS drive (not a USB stick or a FAT/exFAT drive).
5. Delete C:\NucleusApp\content\OoTCoopLongshot (or C:\Nucleus\content\OoTCoopLongshot) and press
   Play again.
Or use the kit's own Local co-op instead: Start Squadala Local Co-op.bat (no Nucleus needed). If it
still fails, run collect-logs.cmd before you start Nucleus again (Nucleus empties its log at its start):
the zip then has Nucleus's own app.log, its error files and debug-log.txt.

More: docs\SETUP.md, and on the web docs/play-lan.md, "Split screen (experimental)", and
tools/nucleus/README.md in https://github.com/daurosk/oot-remake-multiplayer
