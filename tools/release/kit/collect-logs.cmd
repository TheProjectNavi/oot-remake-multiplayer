@echo off
rem Windows PowerShell 5.1 must not get a PowerShell 7 parent's module list: it then finds no Get-FileHash.
setlocal & set "PSModulePath="
rem Zips the game log, coop.ini, the server logs and VERSION.txt into coop-logs-<date>.zip (in "Squadala files"; the folder
rem opens with it selected). Addresses and names are masked in it; attach it to /bugreport on the Squadala! Discord, not to
rem a public issue. The work is Squadala files\scripts\collect-logs.cmd (older kits had only that one).
if not exist "%~dp0Squadala files\scripts\collect-logs.cmd" (echo This kit is still inside its zip file, or its unzip did not finish. Right-click the zip, choose "Extract All...", then run collect-logs.cmd in the folder it made.& pause & exit /b 1)
call "%~dp0Squadala files\scripts\collect-logs.cmd" %*
