@echo off
rem Guided right-pad PRESS recording with Steam (Steam open, no game). Run from anywhere.
cd /d "%~dp0.."
tasklist /FI "IMAGENAME eq steam.exe" | find /I "steam.exe" >nul || (echo Steam is not running. Start Steam, wait until it is fully loaded, then run this again. & pause & exit /b 1)
tasklist /FI "IMAGENAME eq bridge-dev.exe" | find /I "bridge-dev.exe" >nul && (echo The bridge is running. Close it first, then run this again. & pause & exit /b 1)
echo Keep THIS window in front during the test. Use only the RIGHT trackpad. Move the mouse pointer over THIS window first: Steam will click wherever the pointer is.
echo The test lasts about 1 and a half minutes. Each step beeps when it starts.
echo.
pause
tools\capture.exe padpress 0 --guided-press
echo.
echo Recording saved in the captures folder. You can close this window.
pause
