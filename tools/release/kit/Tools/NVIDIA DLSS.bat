@echo off
rem Windows PowerShell 5.1 must not get a PowerShell 7 parent's module list: it then finds no Get-FileHash.
setlocal & set "PSModulePath="
rem NVIDIA DLSS and DLAA for the co-op game (NVIDIA RTX graphics cards). Longshot has DLSS only in a game built with
rem NVIDIA's DLSS SDK, which nobody may pass on: this asks you to accept NVIDIA's license once, then builds the game
rem again with the SDK it downloads (much shorter than the first build). Every later build of this kit keeps DLSS.
rem Then: in the game, Graphics, Upscaler: NVIDIA DLSS. Never share the game folder afterwards (NVIDIA's files).
rem Longshot 4 kits (0.14.0 on): Squadala's own Longshot builder downloads NVIDIA's files and builds the game again
rem with NVIDIA DLSS (about 3 minutes; Start Squadala.bat once first). The license is asked here once; Squadala's profile
rem keeps it for every later start and update. 0.13 kits: as above.
rem Off again: "NVIDIA DLSS.bat" -NoDlss
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0..\Squadala files\scripts\hookshot-build.ps1" -Dlss %*
pause
