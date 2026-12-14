@echo off
rem Windows PowerShell 5.1 must not get a PowerShell 7 parent's module list: it then finds no Get-FileHash.
rem OoT co-op on Hookshot: starts the game (Host and Join are on its title screen), with the updates and the game build done by itself.
rem The first run builds the Hookshot game from your own game (it asks for your .nup once).
setlocal & set "PSModulePath=" & powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\play.ps1" choose -Hookshot %* & (if errorlevel 1 pause) & exit /b
