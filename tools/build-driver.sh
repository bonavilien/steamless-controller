#!/bin/sh
# Builds src/driver into build/driver. Builds only; installs and signs nothing.
set -e
cd "$(dirname "$0")/.."
L=$(ls -d tools/llvm/llvm-mingw-*)/bin
W=tools/wdk/c
mkdir -p build/driver
[ -d build/umdf-overlay ] || node tools/make-umdf-overlay.js
"$L/x86_64-w64-mingw32-clang.exe" -Os -Wall -Wno-unknown-pragmas -Wno-ignored-attributes -c -fms-extensions \
  -DUNICODE -DUMDF_VERSION_MAJOR=2 -DUMDF_VERSION_MINOR=15 -D_Enum_is_bitflag_= -D__analysis_noreturn= "-D__control_entrypoint(x)=" \
  -isystem build/umdf-overlay src/driver/scbpad.c -o build/driver/scbpad.o
"$L/x86_64-w64-mingw32-clang.exe" -shared -static -s build/driver/scbpad.o "$W/Lib/wdf/umdf/x64/2.15/WdfDriverStubUm.lib" -lntdll \
  -Wl,--undefined=FxDriverEntryUm src/driver/scbpad.def -o build/driver/scbpad.dll
rm -f build/driver/scbpad.o
cp src/driver/scbpad.inf build/driver/
ls -l build/driver
