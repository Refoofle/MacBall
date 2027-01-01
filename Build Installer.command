#!/bin/bash
# Builds Trackball.pkg from the source and opens it. Needed once, and after source changes.
# With --app: only builds build/Trackball.app, for trying a change. No installer.
set -Eeuo pipefail
cd "$(dirname "$0")"
exec > >(tee build.log) 2>&1

if ! xcode-select -p >/dev/null 2>&1; then
    echo "Apple's command line tools are needed. Accept the window that opens, then run this again."
    xcode-select --install || true
    exit 1
fi
T="$(mktemp -d)"
trap 'rm -rf "$T"' EXIT
trap 'echo; echo "FAILED at: $BASH_COMMAND"' ERR

echo "Building Trackball..."
C="$T/root/Trackball.app/Contents"
mkdir -p "$C/MacOS" "$C/Resources"
for f in src/*.c src/*.m; do
    ARC=""; [ "${f##*.}" = m ] && ARC="-fobjc-arc"
    clang -std=gnu11 -O2 -Wall $ARC -mmacosx-version-min=13.0 -c "$f" -o "$T/$(basename "$f").o"
done
clang -mmacosx-version-min=13.0 "$T"/*.o -framework Cocoa -framework Carbon -framework AudioToolbox -framework QuartzCore -framework IOKit -framework UniformTypeIdentifiers -o "$C/MacOS/Trackball"
# cat rather than cp: leaves macOS's "downloaded" tag behind.
cat packaging/Info.plist > "$C/Info.plist"
cat packaging/Trackball.icns > "$C/Resources/Trackball.icns"
codesign --force --sign - "$T/root/Trackball.app" 2>/dev/null
codesign --verify --strict "$T/root/Trackball.app"

if [ "${1:-}" = --app ]; then
    rm -rf build/Trackball.app
    mkdir -p build
    mv "$T/root/Trackball.app" build/Trackball.app
    echo "Done: build/Trackball.app"
    exit 0
fi

echo "Making the installer..."
mkdir "$T/scripts"
cat packaging/scripts/preinstall > "$T/scripts/preinstall"
cat packaging/scripts/postinstall > "$T/scripts/postinstall"
codesign -dvvv "$T/root/Trackball.app" 2>&1 | sed -n 's/^CDHash=//p' > "$T/scripts/cdhash"
chmod 755 "$T/scripts/preinstall" "$T/scripts/postinstall"
pkgbuild --quiet --root "$T/root" --component-plist packaging/component.plist --scripts "$T/scripts" \
    --identifier local.trackball.pkg --version 1.5 --install-location /Applications "$T/app.pkg"
productbuild --quiet --distribution packaging/distribution.xml --package-path "$T" Trackball.pkg

echo "Done. Opening Trackball.pkg."
open Trackball.pkg
