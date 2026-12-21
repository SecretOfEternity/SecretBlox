#!/bin/sh
# Builds SecretBlox-Android.apk without Gradle: aapt2 (resources), javac, d8 (or dx), zipalign, apksigner.
# Needs the Android SDK (ANDROID_HOME) with a platform and build-tools, and a JDK. On GitHub the workflow does it.
# Signing: ANDROID_KEYSTORE (path), ANDROID_KEYSTORE_PASS; without them a throwaway key is made (then an update has to
# be installed after removing the old app).
set -e
cd "$(dirname "$0")"
SDK="${ANDROID_HOME:-${ANDROID_SDK_ROOT:-/usr/lib/android-sdk}}"
BT=$(ls -d "$SDK"/build-tools/*/ | sort -V | tail -1)
PLAT=$(ls -d "$SDK"/platforms/android-*/ | sed 's|.*/android-\([0-9]*\)/$|\1 &|' | sort -n | tail -1 | cut -d' ' -f2)
JAR="$PLAT/android.jar"
BUILD=$(sed -n 's/^build=//p' ../VERSION)
VERSION=$(sed -n 's/^version=//p' ../VERSION)
echo "SDK: $BT, $JAR, version $VERSION ($BUILD)"
rm -rf build
mkdir -p build/gen build/classes build/res
"$BT/aapt2" compile --dir res -o build/res.zip
"$BT/aapt2" link -I "$JAR" --manifest AndroidManifest.xml -A assets -o build/base.apk --java build/gen \
  --min-sdk-version 24 --target-sdk-version 34 --version-code "$BUILD" --version-name "$VERSION" build/res.zip
javac -nowarn -source 8 -target 8 -encoding UTF-8 -Xlint:-options -cp "$JAR" -d build/classes \
  $(find src build/gen -name '*.java')
if [ -x "$BT/d8" ]; then
  "$BT/d8" --release --lib "$JAR" --min-api 24 --output build $(find build/classes -name '*.class')
else
  "$BT/dx" --dex --min-sdk-version=24 --output=build/classes.dex build/classes
fi
cp build/base.apk build/unsigned.apk
(cd build && zip -q unsigned.apk classes.dex)
"$BT/zipalign" -f -p 4 build/unsigned.apk build/aligned.apk
KS="${ANDROID_KEYSTORE:-}"
PASS="${ANDROID_KEYSTORE_PASS:-}"
if [ -z "$KS" ] || [ ! -s "$KS" ]; then
  echo "No signing key given: making a throwaway one"
  KS=build/throwaway.jks
  PASS=throwaway
  keytool -genkeypair -keystore "$KS" -storepass "$PASS" -keypass "$PASS" -alias secretblox -keyalg RSA -keysize 2048 \
    -validity 10000 -dname "CN=SecretBlox" >/dev/null 2>&1
fi
"$BT/apksigner" sign --ks "$KS" --ks-pass "pass:$PASS" --v4-signing-enabled false --out SecretBlox-Android.apk build/aligned.apk
"$BT/apksigner" verify SecretBlox-Android.apk
echo "Done / Fatto: $(pwd)/SecretBlox-Android.apk"
