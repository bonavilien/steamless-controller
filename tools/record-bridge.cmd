@echo off
rem Guided sticks/triggers recording with the bridge. Steam must be closed. Run from anywhere.
cd /d "%~dp0.."
tasklist /FI "IMAGENAME eq steam.exe" | find /I "steam.exe" >nul && (echo Steam is running. Close Steam completely, then run this again. & pause & exit /b 1)
echo Starting the bridge...
start "bridge" /B build\bridge-dev.exe --drive --driver > build\record-bridge.log 2>&1
timeout /t 3 /nobreak >nul
echo.
echo Follow the steps on screen. Each step beeps when it starts.
tools\capture.exe bridgex 0 --xinput --guided
taskkill /IM bridge-dev.exe /F >nul 2>&1
echo.
echo Recording saved in the captures folder. You can close this window.
pause
