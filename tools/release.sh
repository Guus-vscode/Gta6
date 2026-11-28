#!/bin/sh
# ======================================================================
#  Builds the prebuilt game binaries in bin/ for Windows and Linux.
#  Uses Zig to cross compile both from any machine:
#      ZIG=/path/to/zig tools/release.sh
# ======================================================================
set -e
cd "$(dirname "$0")/.."
ZIG=${ZIG:-zig}
FLAGS="-std=c++17 -O2 -fno-exceptions -fno-rtti -fno-threadsafe-statics"
mkdir -p bin
echo "Windows x64..."
"$ZIG" cc -x c++ $FLAGS -target x86_64-windows-gnu -s -Wl,--subsystem,windows src/main.cpp -x none res/neonpalms.rc -o bin/NeonPalms.exe -lgdi32 -luser32 -lwinmm
echo "Linux x64..."
"$ZIG" cc -x c++ $FLAGS -target x86_64-linux-gnu.2.17 -s src/main.cpp -o bin/neonpalms-linux -ldl -lpthread -lm
rm -f bin/*.pdb bin/*.lib
ls -la bin
