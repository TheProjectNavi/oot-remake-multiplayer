@echo off
rem Windows PowerShell 5.1 must not get a PowerShell 7 parent's module list: it then finds no Get-FileHash.
rem Starts the co-op server. Usage: start-server.cmd [port]   (default @PORT@)
rem The output is also written to logs\server-<date>.log. Ctrl+C stops it.
setlocal & set "PSModulePath=" & powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\start-server.ps1" %*
