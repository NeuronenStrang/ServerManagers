#!/bin/sh
# Baut die APK ohne Gradle. Nötig: Java 17+, ANDROID_JAR (platforms/android-35/android.jar), BUILD_TOOLS (build-tools/35.x)
# und ein Signaturschlüssel: KEYSTORE, KEYSTORE_PASS. Updates lassen sich nur mit demselben Schlüssel installieren.
set -e
cd "$(dirname "$0")"
: "${ANDROID_JAR:?}" "${BUILD_TOOLS:?}" "${KEYSTORE:?}" "${KEYSTORE_PASS:?}"
OUT=${OUT:-build}; rm -rf "$OUT"; mkdir -p "$OUT/assets" "$OUT/gen" "$OUT/classes"
cp ../ui/index.html "$OUT/assets/"
cp ../../firmware/EinmessAmp-update.bin "$OUT/assets/firmware.bin"
sed -n 's/#define FW_VERSION "\(.*\)"/\1/p' ../../src/config.h > "$OUT/assets/firmware.txt"
"$BUILD_TOOLS/aapt2" compile --dir res -o "$OUT/res.zip"
"$BUILD_TOOLS/aapt2" link -o "$OUT/base.apk" -I "$ANDROID_JAR" --manifest AndroidManifest.xml --java "$OUT/gen" -A "$OUT/assets" "$OUT/res.zip"
find java "$OUT/gen" -name '*.java' > "$OUT/files"
javac -encoding UTF-8 -source 17 -target 17 -Xlint:-options -cp "$ANDROID_JAR" -d "$OUT/classes" @"$OUT/files" 2>&1 || exit 1
(cd "$OUT/classes" && jar cf ../classes.jar .)
"$BUILD_TOOLS/d8" --release --min-api 26 --lib "$ANDROID_JAR" --output "$OUT" "$OUT/classes.jar"
(cd "$OUT" && zip -q base.apk classes.dex)
"$BUILD_TOOLS/zipalign" -f 4 "$OUT/base.apk" "$OUT/aligned.apk"
"$BUILD_TOOLS/apksigner" sign --ks "$KEYSTORE" --ks-pass env:KEYSTORE_PASS --out "$OUT/EinmessAmp.apk" "$OUT/aligned.apk"
