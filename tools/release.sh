#!/bin/sh
# ======================================================================
#  Builds the prebuilt game binaries in bin/ for Windows, Linux and macOS and
#  writes bin/version.txt, which the in-game updater reads.
#  Every run raises the build number in src/version.h (set NO_BUMP=1 to
#  rebuild the same build). Uses Zig to cross compile from any machine:
#      ZIG=/path/to/zig tools/release.sh
# ======================================================================
set -e
cd "$(dirname "$0")/.."
ZIG=${ZIG:-zig}
FLAGS="-std=c++17 -O2 -fno-exceptions -fno-rtti -fno-threadsafe-statics"

BUILD=$(grep -o 'NP_BUILD [0-9]*' src/version.h | awk '{print $2}')
if [ "${NO_BUMP:-0}" != "1" ]; then
    BUILD=$((BUILD + 1))
    sed -i.bak "s/#define NP_BUILD [0-9]*/#define NP_BUILD $BUILD/" src/version.h
    rm -f src/version.h.bak
fi
VERSION=$(grep -o 'NP_VERSION_NAME "[^"]*"' src/version.h | cut -d'"' -f2)
echo "Building version $VERSION, build $BUILD"

mkdir -p bin
echo "Windows x64..."
"$ZIG" cc -x c++ $FLAGS -target x86_64-windows-gnu -s -Wl,--subsystem,windows src/main.cpp -x none res/neonpalms.rc -o bin/NeonPalms.exe -lgdi32 -luser32 -lwinmm
echo "Linux x64..."
"$ZIG" cc -x c++ $FLAGS -target x86_64-linux-gnu.2.17 -s src/main.cpp -o bin/neonpalms-linux -ldl -lpthread -lm
echo "macOS Apple silicon..."
"$ZIG" cc -x c++ $FLAGS -target aarch64-macos -s src/main.cpp -o bin/neonpalms-mac-arm64
echo "macOS Intel..."
"$ZIG" cc -x c++ $FLAGS -target x86_64-macos -s src/main.cpp -o bin/neonpalms-mac-x64
rm -f bin/*.pdb bin/*.lib

sha() { if command -v sha256sum >/dev/null 2>&1; then sha256sum "$1" | cut -d' ' -f1; else shasum -a 256 "$1" | cut -d' ' -f1; fi; }
size() { wc -c < "$1" | tr -d ' '; }
{
    echo "build=$BUILD"
    echo "version=$VERSION"
    echo "windows_size=$(size bin/NeonPalms.exe)"
    echo "windows_sha256=$(sha bin/NeonPalms.exe)"
    echo "linux_size=$(size bin/neonpalms-linux)"
    echo "linux_sha256=$(sha bin/neonpalms-linux)"
    echo "mac_arm64_size=$(size bin/neonpalms-mac-arm64)"
    echo "mac_arm64_sha256=$(sha bin/neonpalms-mac-arm64)"
    echo "mac_x64_size=$(size bin/neonpalms-mac-x64)"
    echo "mac_x64_sha256=$(sha bin/neonpalms-mac-x64)"
} > bin/version.txt
cat bin/version.txt
ls -la bin
