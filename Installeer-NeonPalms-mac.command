#!/bin/bash
# =====================================================================
#  NEON PALMS installer / updater for macOS
#  Dubbelklik dit bestand (of: bash Installeer-NeonPalms-mac.command).
#  - installeert het spel als ~/Applications/NEON PALMS.app
#  - kijkt op GitHub of er een nieuwere versie is en haalt die op
#  - controleert de download met een SHA-256 vingerafdruk
#  - start het spel
# =====================================================================
set -u
BASE="https://raw.githubusercontent.com/Guus-vscode/Gta6/HEAD/bin"
APP="$HOME/Applications/NEON PALMS.app"
BIN="$APP/Contents/MacOS/neonpalms"
if [ "$(uname -m)" = "arm64" ]; then FILE="neonpalms-mac-arm64"; KEY="mac_arm64"; else FILE="neonpalms-mac-x64"; KEY="mac_x64"; fi

echo
echo "  ============================================="
echo "     NEON PALMS  -  installeren / bijwerken"
echo "  ============================================="
echo

mkdir -p "$APP/Contents/MacOS"
TMPVER="$(mktemp -t neonpalms_version)"
if ! curl -fsSL "$BASE/version.txt?nocache=$RANDOM$RANDOM" -o "$TMPVER"; then
    echo "  Kon GitHub niet bereiken. Controleer je internetverbinding."
    [ -x "$BIN" ] && { echo "  Ik start de versie die al op je Mac staat."; open "$APP"; }
    exit 1
fi
BUILD="$(grep '^build=' "$TMPVER" | cut -d= -f2)"
WANT="$(grep "^${KEY}_sha256=" "$TMPVER" | cut -d= -f2)"
if [ -z "$WANT" ]; then
    echo "  Er is nog geen Mac-versie op GitHub."
    exit 1
fi
HAVE=""
[ -f "$BIN" ] && HAVE="$(shasum -a 256 "$BIN" | cut -d' ' -f1)"
if [ "$HAVE" = "$WANT" ]; then
    echo "  Je hebt de nieuwste versie al (build $BUILD)."
else
    if [ -f "$BIN" ]; then echo "  Nieuwe versie gevonden: build $BUILD. Bijwerken..."; else echo "  NEON PALMS installeren (build $BUILD)..."; fi
    TMPBIN="$BIN.download"
    if ! curl -fL --progress-bar "$BASE/$FILE?build=$BUILD" -o "$TMPBIN"; then
        echo "  Download mislukt."
        exit 1
    fi
    GOT="$(shasum -a 256 "$TMPBIN" | cut -d' ' -f1)"
    if [ "$GOT" != "$WANT" ]; then
        echo "  Het gedownloade bestand klopt niet (GitHub is misschien nog aan het bijwerken). Probeer het later opnieuw."
        rm -f "$TMPBIN"
        exit 1
    fi
    chmod +x "$TMPBIN"
    mv -f "$TMPBIN" "$BIN"
    xattr -dr com.apple.quarantine "$APP" 2>/dev/null || true
    echo "  Klaar: build $BUILD staat erop."
fi
cat > "$APP/Contents/Info.plist" << 'PLIST'
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
    <key>CFBundleName</key><string>NEON PALMS</string>
    <key>CFBundleDisplayName</key><string>NEON PALMS</string>
    <key>CFBundleIdentifier</key><string>com.neonpalms.game</string>
    <key>CFBundleExecutable</key><string>neonpalms</string>
    <key>CFBundlePackageType</key><string>APPL</string>
    <key>CFBundleVersion</key><string>1</string>
    <key>NSHighResolutionCapable</key><true/>
    <key>LSMinimumSystemVersion</key><string>10.15</string>
</dict>
</plist>
PLIST
cp "$TMPVER" "$APP/Contents/version.txt"
rm -f "$TMPVER"
echo
echo "  NEON PALMS staat in je map Apps (~/Applications). Veel plezier!"
open "$APP"
