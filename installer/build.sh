#!/bin/sh
# Builds Steamless Controller: build/app.ico, build/steamless.exe (background app), build/steamless-settings.exe and
# build/SteamlessController-Setup.exe. Run from the project folder. The driver package (build/driver) must already be built.
set -e
B=tools/llvm/llvm-mingw-20261117-ucrt-x86_64/bin
CXX=$B/x86_64-w64-mingw32-clang++.exe
W="-std=c++20 -Os -Wall -Wextra -Wno-missing-field-initializers -static -s -mwindows"
$CXX -std=c++20 -O1 -municode -static tools/mkicon.cpp -o build/mkicon.exe -lgdiplus -lole32 -ldwmapi -luser32 -lgdi32 && ./build/mkicon.exe
$B/x86_64-w64-mingw32-windres.exe src/app.rc -O coff -o build/app.res
$CXX $W -DSCB_TRAY src/main.cpp build/app.res -o build/steamless.exe -lhid -lsetupapi -lcfgmgr32 -lpowrprof -lshell32 -lwinhttp -lbcrypt -lwintrust -lcrypt32 -lgdiplus -ldwmapi -lole32 -lshcore -lmsimg32
$CXX $W -municode src/settings_app.cpp build/app.res -o build/steamless-settings.exe -lgdiplus -ldwmapi -lole32 -luser32 -lgdi32 -ladvapi32 -lshcore -lmsimg32
$B/x86_64-w64-mingw32-windres.exe installer/setup.rc -O coff -o build/setup.res
$CXX $W -municode installer/setup.cpp build/setup.res -o build/SteamlessController-Setup.exe -lsetupapi -lnewdev -lcrypt32 -lole32 -loleaut32 -luuid -lshell32
ls -l build/steamless.exe build/steamless-settings.exe build/SteamlessController-Setup.exe
