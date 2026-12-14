@echo off
rem Windows PowerShell 5.1 must not get a PowerShell 7 parent's module list: it then finds no Get-FileHash.
rem "Uninstall Squadala.bat" removes Squadala's Longshot 4 install from this PC (%LOCALAPPDATA%\Squadala: its game, program,
rem settings and the desktop shortcut). It asks first, and asks whether to keep your saves (Enter keeps them). Your own
rem Longshot and its launcher are never touched. Close the game first.
setlocal & set "PSModulePath=" & powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0..\Squadala files\scripts\uninstall.ps1" %* & pause & exit /b
