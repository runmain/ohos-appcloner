#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
SDK="${ANDROID_SDK_ROOT:-${ANDROID_HOME:-$HOME/Library/Android/sdk}}"
if [[ ! -d "$SDK" ]]; then SDK="$HOME/Android/Sdk"; fi
JDK="${JAVA_HOME:-/Applications/DevEco-Studio.app/Contents/jbr/Contents/Home}"
JAVAC="${JDK}/bin/javac"
[[ -x "$JAVAC" ]] || JAVAC="$(command -v javac)"
BT="${ANDROID_BUILD_TOOLS:-$SDK/build-tools/36.0.0}"
JAR="${ANDROID_JAR:-$SDK/platforms/android-35/android.jar}"
OUT="${1:-$ROOT/.build/fixture}"
mkdir -p "$OUT/classes" "$OUT/dex"
"$JAVAC" --release 11 -Xlint:all -Werror -classpath "$JAR" -d "$OUT/classes" \
  "$ROOT/tools/fixtures/FixtureActivity.java" "$ROOT/tools/fixtures/FixtureApplication.java"
"$BT/d8" --min-api 28 --lib "$JAR" --output "$OUT/dex" \
  "$OUT/classes/com/appcloner/fixture/FixtureActivity.class" \
  "$OUT/classes/com/appcloner/fixture/FixtureApplication.class"
"$BT/aapt2" link -I "$JAR" --manifest "$ROOT/tools/fixtures/AndroidManifest.xml" -o "$OUT/fixture.apk"
"$BT/aapt2" link -I "$JAR" --manifest "$ROOT/tools/fixtures/AndroidManifestFallback.xml" -o "$OUT/fixture-fallback.apk"
python3 - "$OUT" <<'PY'
import pathlib, sys, zipfile
p = pathlib.Path(sys.argv[1])
for name in ('fixture.apk', 'fixture-fallback.apk'):
    with zipfile.ZipFile(p / name, 'a') as z:
        z.write(p / 'dex/classes.dex', 'classes.dex')
        z.writestr('res/raw/protected.bin', bytes(range(256)) * 5000)
        z.writestr('assets/protected.bin', bytes(reversed(range(256))) * 2500)
        z.writestr('lib/arm64-v8a/libfixture.so', b'controlled-test-native-bytes' * 600)
        z.writestr('META-INF/OLD.SF', b'old signature')
        z.writestr('META-INF/OLD.RSA', b'old signature')
        z.writestr('META-INF/MANIFEST.MF', b'old signature')
        z.writestr('META-INF/services/preserved', b'metadata retained')
PY
printf '%s\n' "$OUT/fixture.apk"
