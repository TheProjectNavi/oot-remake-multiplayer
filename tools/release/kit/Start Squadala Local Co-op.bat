@echo off
rem "Start Squadala Local Co-op.bat": local co-op on this PC (2 to 4 players: a game window and a controller each) without
rem pressing a key while "Start Squadala.bat" starts. It sets OOT_COOP_LOCAL_SETUP=1 and runs "Start Squadala.bat", so the
rem update, the game build and every check stay the same; before any game opens the local co-op setup window opens,
rem filled in with the last setup (scripts\local-setup.ps1: players, layout, monitors, names; Enter = Start).
rem "Start Squadala Local Co-op.bat 3" skips the window (2, 3 or 4: OOT_COOP_LOCAL_PLAYERS, the saved layout; any further
rem arguments go on to the start). Its own zip check first: a double-click inside the zip has no "Start Squadala.bat"
rem beside it. All on one line: an update may replace this file while it runs.
if not exist "%~dp0Squadala files\scripts\start.ps1" (echo This kit is still inside its zip file, or its unzip did not finish. Right-click the zip, choose "Extract All...", then start "Start Squadala Local Co-op.bat" in the folder it made.& pause & exit /b 1) else if "%~1"=="2" (set "OOT_COOP_LOCAL_PLAYERS=2" & call "%~dp0Start Squadala.bat" %2 %3 %4 %5 %6 %7 %8 %9 & (if errorlevel 1 (exit /b 1) else exit /b 0)) else if "%~1"=="3" (set "OOT_COOP_LOCAL_PLAYERS=3" & call "%~dp0Start Squadala.bat" %2 %3 %4 %5 %6 %7 %8 %9 & (if errorlevel 1 (exit /b 1) else exit /b 0)) else if "%~1"=="4" (set "OOT_COOP_LOCAL_PLAYERS=4" & call "%~dp0Start Squadala.bat" %2 %3 %4 %5 %6 %7 %8 %9 & (if errorlevel 1 (exit /b 1) else exit /b 0)) else (set "OOT_COOP_LOCAL_SETUP=1" & call "%~dp0Start Squadala.bat" %* & (if errorlevel 1 (exit /b 1) else exit /b 0))
