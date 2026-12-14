@echo off
rem Windows PowerShell 5.1 must not get a PowerShell 7 parent's module list: it then finds no Get-FileHash.
rem Join.bat starts this for an invite code: the helper the game connects to on 127.0.0.1
rem (docs\play-online.md, "Host.bat and an invite code"). Keep its window open while you play.
setlocal & set "PSModulePath=" & powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\start-join.ps1" %*
