@echo off
rem Windows PowerShell 5.1 must not get a PowerShell 7 parent's module list: it then finds no Get-FileHash.
setlocal & set "PSModulePath="
rem Makes the puppet pack (how you see the other players) from your own game file.
rem Longshot kit ("Start Squadala.bat"): in the co-op game this kit built (hookshot-build.ps1 -PackOnly).
rem Squadala on Longshot 4 (scripts\squadala-builders.json or longshot4\Longshot.exe): into the Squadala profile (puppet-pack.ps1 -Squadala).
rem Emulator kit: into emulator\user, from the romfs or .nup (SETUP.md says how).
if exist "%~dp0scripts\squadala-builders.json" (powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\puppet-pack.ps1" -Squadala %*) else if exist "%~dp0longshot4\Longshot.exe" (powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\puppet-pack.ps1" -Squadala %*) else if exist "%~dp0Start Squadala.bat" (powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\hookshot-build.ps1" -PackOnly %*) else (powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\puppet-pack.ps1" %*)
pause
