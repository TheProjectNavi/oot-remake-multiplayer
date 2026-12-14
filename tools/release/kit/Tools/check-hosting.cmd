@echo off
rem Windows PowerShell 5.1 must not get a PowerShell 7 parent's module list: it then finds no Get-FileHash.
setlocal & set "PSModulePath="
rem Checks this PC for hosting: the server running, the firewall rule, who may join.
rem It only reads and prints what is wrong and the exact command to fix it; it changes nothing.
rem Run it while you host a game (the server window of the game's Host is open).
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0..\Squadala files\scripts\check-hosting.ps1" %*
pause
