#!/usr/bin/env bash
set -euo pipefail
umask 077
HERE="$(cd "$(dirname "$0")" && pwd)"
SDK="${ANDROID_HOME:-${ANDROID_SDK_ROOT:-$HOME/Library/Android/sdk}}"
BT="${ANDROID_BUILD_TOOLS:-$SDK/build-tools/36.0.0}"
JAR="${ANDROID_JAR:-$SDK/platforms/android-35/android.jar}"
OUT="${1:?supply an empty private output directory}"
mkdir -p "$OUT"
OUT="$(cd "$OUT" && pwd)"
cd "$HERE"
mkdir "$OUT/classes" "$OUT/dex" "$OUT/assets"
export JAVA_HOME="${JAVA_HOME:-/Applications/DevEco-Studio.app/Contents/jbr/Contents/Home}"
export PATH="$JAVA_HOME/bin:$PATH"
javac --release 11 -classpath "$JAR" -d "$OUT/classes" Probe.java LocationProbe.java
"$BT/d8" --min-api 28 --lib "$JAR" --output "$OUT/dex" "$OUT"/classes/com/appcloner/parity/*.class
printf '[req]\ndistinguished_name=dn\nx509_extensions=server\n[dn]\n[server]\nsubjectAltName=IP:127.0.0.1\n' > "$OUT/local.cnf"
openssl req -newkey rsa:2048 -nodes -x509 -days 3 -config "$OUT/local.cnf" -subj '/CN=localhost' -keyout "$OUT/local.key" -out "$OUT/assets/local.crt" 2>"$OUT/openssl.log"
"$BT/aapt2" link -I "$JAR" --manifest AndroidManifest.xml -A "$OUT/assets" -o "$OUT/raw.apk"
zip -qj "$OUT/raw.apk" "$OUT/dex/classes.dex"
"$BT/zipalign" 4 "$OUT/raw.apk" "$OUT/aligned.apk"
export LAB_PASS="$(openssl rand -hex 16)"
keytool -genkeypair -keystore "$OUT/test.p12" -alias fixture -storepass:env LAB_PASS -keyalg RSA -keysize 2048 -validity 30 -dname 'CN=Parity Lab'
"$BT/apksigner" sign --ks "$OUT/test.p12" --ks-pass env:LAB_PASS --out "$OUT/parity.apk" "$OUT/aligned.apk"
"$BT/apksigner" verify --min-sdk-version 28 --verbose "$OUT/parity.apk"
