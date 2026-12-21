#!/bin/sh
# Compila SecretBlox.app (universale: Apple Silicon e Intel). Serve un Mac con Xcode o i Command Line Tools.
# Su GitHub lo fa da solo il workflow .github/workflows/build.yml.
set -e
cd "$(dirname "$0")"
rm -rf build
mkdir -p build
APP=build/SecretBlox.app
mkdir -p "$APP/Contents/MacOS" "$APP/Contents/Resources"
SDK=$(xcrun --sdk macosx --show-sdk-path)
for ARCH in arm64 x86_64; do
  swiftc -O -sdk "$SDK" -target "$ARCH-apple-macos13.0" main.swift window.swift lang.swift changelog.swift -o "build/SecretBlox-$ARCH"
done
lipo -create build/SecretBlox-arm64 build/SecretBlox-x86_64 -output "$APP/Contents/MacOS/SecretBlox"
cp Info.plist "$APP/Contents/Info.plist"
cp ../linux/icone/banner.png "$APP/Contents/Resources/banner.png"
cp ../linux/icone/galaxy.jpg "$APP/Contents/Resources/galaxy.jpg"
mkdir -p build/AppIcon.iconset
for S in 16 32 128 256 512; do
  sips -z $S $S icon_1024.png --out "build/AppIcon.iconset/icon_${S}x${S}.png" >/dev/null
  D=$((S * 2))
  sips -z $D $D icon_1024.png --out "build/AppIcon.iconset/icon_${S}x${S}@2x.png" >/dev/null
done
iconutil -c icns build/AppIcon.iconset -o "$APP/Contents/Resources/AppIcon.icns"
codesign --force --deep --sign - "$APP"
cp LEGGIMI.txt README.txt build/
cd build
ditto -c -k --sequesterRsrc --keepParent SecretBlox.app SecretBlox.zip
mkdir -p SecretBlox-Mac && cp -R SecretBlox.app LEGGIMI.txt README.txt SecretBlox-Mac/
ditto -c -k --sequesterRsrc --keepParent SecretBlox-Mac SecretBlox-Mac.zip
echo "Fatto: $(pwd)/SecretBlox-Mac.zip"
