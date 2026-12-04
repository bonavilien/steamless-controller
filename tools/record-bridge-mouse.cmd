@echo off
rem Right-trackpad recording with the bridge moving the cursor (40 s). Steam must be closed. Run from anywhere.
cd /d "%~dp0.."
tasklist /FI "IMAGENAME eq steam.exe" | find /I "steam.exe" >nul && (echo Steam is running. Close Steam completely, then run this again. & pause & exit /b 1)
tasklist /FI "IMAGENAME eq bridge-dev.exe" | find /I "bridge-dev.exe" >nul && (echo The bridge is already running. Close its window first, then run this again. & pause & exit /b 1)
echo Starting the bridge...
start "bridge" /B build\bridge-dev.exe --drive --driver -v > build\record-bridge-mouse.log 2>&1
timeout /t 3 /nobreak >nul
echo.
echo For 40 seconds: FAST swipes and flicks on the RIGHT pad, lifting at the end of each. Do not touch your real mouse.
tools\capture.exe bridgemouse 40
taskkill /IM bridge-dev.exe /F >nul 2>&1
echo.
echo Recording saved. You can close this window.
pause
