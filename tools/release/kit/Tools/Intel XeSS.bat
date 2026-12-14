@echo off
rem Windows PowerShell 5.1 must not get a PowerShell 7 parent's module list: it then finds no Get-FileHash.
setlocal & set "PSModulePath="
rem Intel XeSS and its native AA for the co-op game (Intel Arc, and most AMD and NVIDIA graphics cards too). Every game
rem has Intel XeSS; it needs only Intel's library (libxess.dll) beside the game: this asks you to accept Intel's license
rem once, then downloads it into the game folder (no game build). Every later build of this kit keeps it.
rem Then: in the game, Graphics, Upscaler: Intel XeSS (or Intel XeSS Native AA).
rem Longshot 4 kits (0.14.0 on): Squadala's own Longshot builder downloads Intel's files and builds the game again
rem with Intel XeSS (about 3 minutes; Start Squadala.bat once first). The license is asked here once; Squadala's profile
rem keeps it for every later start and update. 0.13 kits: as above.
rem Off again: "Intel XeSS.bat" -NoXess
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0..\Squadala files\scripts\hookshot-build.ps1" -Xess %*
pause
