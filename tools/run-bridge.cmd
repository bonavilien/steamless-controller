@echo off
rem Runs the bridge in this window with the layout in config\layout.ini. Close this window (or press Ctrl+C) to stop it.
cd /d "%~dp0.."
tasklist /FI "IMAGENAME eq steam.exe" | find /I "steam.exe" >nul && (echo Steam is running. Close Steam completely ^(tray icon - Exit^), then run this again. & pause & exit /b 1)
tasklist /FI "IMAGENAME eq bridge-dev.exe" | find /I "bridge-dev.exe" >nul && (echo The bridge is already running in another window. & pause & exit /b 1)
echo Bridge running. Close this window to stop it.
build\bridge-dev.exe --drive --driver
pause
