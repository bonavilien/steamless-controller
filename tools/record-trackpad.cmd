@echo off
rem Guided right-trackpad recording with Steam (Steam open, no game). Run from anywhere.
cd /d "%~dp0.."
tasklist /FI "IMAGENAME eq steam.exe" | find /I "steam.exe" >nul || (echo Steam is not running. Start Steam, wait until it is fully loaded, then run this again. & pause & exit /b 1)
tasklist /FI "IMAGENAME eq bridge-dev.exe" | find /I "bridge-dev.exe" >nul && (echo The bridge is running. Close it first, then run this again. & pause & exit /b 1)
echo Keep THIS window in front during the test. Use only the RIGHT trackpad.
echo The test lasts about 2 and a half minutes. Each step beeps when it starts.
echo.
pause
tools\capture.exe trackpadsteam 0 --guided-trackpad
echo.
echo Recording saved in the captures folder. You can close this window.
pause
