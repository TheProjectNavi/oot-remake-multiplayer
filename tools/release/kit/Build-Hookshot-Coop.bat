@echo off
rem Windows PowerShell 5.1 must not get a PowerShell 7 parent's module list: it then finds no Get-FileHash.
setlocal & set "PSModulePath="
rem Builds a co-op Longshot game on this PC from your own game files (Longshot: git.magicbean.dev/MagicBeanDev/Longshot,
rem Team MagicBean's static recompilation; it needs a graphics card with mesh shaders). First run: 10 to 45 minutes and
rem about 60 GB free. After Update.bat, run it again: it only reinstalls co-op unless a new build is needed.
rem Options: -Game <your .nup>, -Out <game folder>, -Language en-US, -Rebuild (SETUP.md, "Play on Hookshot").
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\hookshot-build.ps1" %*
pause
