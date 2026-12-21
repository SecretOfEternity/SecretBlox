#!/bin/sh
# Checks that every part of SecretBlox says the same version as the VERSION file (the update check depends on it:
# a program that says an older build than version.txt would keep asking to update).
cd "$(dirname "$0")/.." || exit 1
build=$(sed -n 's/^build=//p' VERSION)
version=$(sed -n 's/^version=//p' VERSION)
short=$(echo "$version" | cut -d' ' -f1)
bad=0
check() {   # file, text that must be in it
    if ! grep -qF -- "$2" "$1"; then echo "VERSION MISMATCH: $1 lacks: $2"; bad=1; fi
}
check windows/SecretBlox.cpp "#define SB_BUILD $build"
check windows/SecretBlox.cpp "#define SB_VERSION L\"$version\""
check windows/installer.nsi "!define VERSION \"$version\""
check linux/sorgente/secretblox.cpp "#define SB_BUILD $build"
check linux/sorgente/secretblox.cpp "#define VERSION \"$version\""
check linux/sorgente/gui.cpp "#define SB_BUILD $build"
check linux/sorgente/gui.cpp "#define VERSION \"$version\""
check mac/main.swift "let sbBuild = $build"
check android/src/io/github/secretofeternity/secretblox/MainActivity.java "static final int BUILD = $build;"
check android/src/io/github/secretofeternity/secretblox/MainActivity.java "static final String VERSION = \"$version\";"
check mac/main.swift "let sbVersion = \"$version\""
check mac/Info.plist "<key>CFBundleShortVersionString</key><string>$short</string>"
[ $bad = 0 ] && echo "version $version (build $build): all parts agree"
exit $bad
