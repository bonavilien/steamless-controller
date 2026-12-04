@echo off
rem Guided reference capture. Run from the project folder: tools\run-captures.cmd
cd /d "%~dp0.."
echo Controller on, Steam running, no game, focus this window. Do not touch any other mouse.
for %%G in (slowH fastH slowV fastV diag flickH flickD) do (
  for %%R in (1 2 3 4 5) do (
    echo.
    echo === %%G repeat %%R of 5 ===
    if "%%G"=="slowH" echo Right pad: lift, then 8 slow left-right swipes, lifting between each.
    if "%%G"=="fastH" echo Right pad: 8 fast left-right swipes, lifting between each.
    if "%%G"=="slowV" echo Right pad: 8 slow up-down swipes, lifting between each.
    if "%%G"=="fastV" echo Right pad: 8 fast up-down swipes, lifting between each.
    if "%%G"=="diag"  echo Right pad: 4 slow then 4 fast diagonal swipes, lifting between each.
    if "%%G"=="flickH" echo Right pad: 6 fast horizontal flicks, lift at the end of each and wait 2 seconds.
    if "%%G"=="flickD" echo Right pad: 6 fast diagonal flicks, lift at the end of each and wait 2 seconds.
    pause
    tools\capture.exe %%G_r%%R 25
  )
)
echo Finished. Files are in captures\
