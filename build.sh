#!/bin/sh
# ======================================================================
#  NEON PALMS - Linux build script
#
#  Uses your system C++ compiler (g++ or clang++) when it exists.
#  Otherwise it downloads a portable compiler (Zig) into ./tools first,
#  so nothing has to be installed.
#
#  Usage:  ./build.sh          build and run
#          ./build.sh norun    only build
#          ./build.sh zig      force the bundled Zig compiler
# ======================================================================
set -e
cd "$(dirname "$0")"

if [ "$(uname -s)" = "Darwin" ]; then
    echo "macOS is not supported yet (the engine has Windows and Linux backends)."
    exit 1
fi

ZIG_VERSION=0.16.0
ARCH=$(uname -m)
case "$ARCH" in
    x86_64|amd64) ZARCH=x86_64 ;;
    aarch64|arm64) ZARCH=aarch64 ;;
    *) ZARCH=$ARCH ;;
esac
ZIG_NAME="zig-$ZARCH-linux-$ZIG_VERSION"
ZIG="tools/$ZIG_NAME/zig"

FLAGS="-std=c++17 -O2 -fno-exceptions -fno-rtti -fno-threadsafe-statics"
LIBS="-ldl -lpthread -lm"

use_zig() {
    if [ ! -x "$ZIG" ]; then
        echo "[1/2] Downloading the portable Zig compiler $ZIG_VERSION (one time only)..."
        mkdir -p tools
        if command -v curl >/dev/null 2>&1; then
            curl -fL -o tools/zig.tar.xz "https://ziglang.org/download/$ZIG_VERSION/$ZIG_NAME.tar.xz"
        else
            wget -O tools/zig.tar.xz "https://ziglang.org/download/$ZIG_VERSION/$ZIG_NAME.tar.xz"
        fi
        tar -xf tools/zig.tar.xz -C tools
        rm -f tools/zig.tar.xz
    fi
    echo "[2/2] Compiling NEON PALMS with Zig..."
    "$ZIG" cc -x c++ $FLAGS src/main.cpp -o neonpalms $LIBS
}

if [ "$1" = "zig" ]; then
    use_zig
elif command -v g++ >/dev/null 2>&1; then
    echo "Compiling NEON PALMS with g++..."
    gcc -x c++ $FLAGS src/main.cpp -o neonpalms $LIBS
elif command -v clang++ >/dev/null 2>&1; then
    echo "Compiling NEON PALMS with clang..."
    clang -x c++ $FLAGS src/main.cpp -o neonpalms $LIBS
else
    use_zig
fi

echo "Done! ./neonpalms is ready."
if [ "$1" != "norun" ]; then
    ./neonpalms
fi
