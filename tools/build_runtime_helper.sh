#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
SDK="${ANDROID_SDK_ROOT:-${ANDROID_HOME:-$HOME/Library/Android/sdk}}"
if [[ ! -d "$SDK" ]]; then SDK="$HOME/Android/Sdk"; fi
JDK="${JAVA_HOME:-/Applications/DevEco-Studio.app/Contents/jbr/Contents/Home}"
JAVAC="$JDK/bin/javac"
[[ -x "$JAVAC" ]] || JAVAC="$(command -v javac)"
BT="${ANDROID_BUILD_TOOLS:-$SDK/build-tools/36.0.0}"
JAR="${ANDROID_JAR:-$SDK/platforms/android-35/android.jar}"
[[ -f "$JAR" && -x "$BT/d8" ]] || { printf 'Android SDK android.jar/d8 missing\n' >&2; exit 2; }
WORK="$ROOT/.build/runtime-helper"
TARGET="$ROOT/entry/src/main/resources/rawfile"
mkdir -p "$WORK/classes" "$WORK/dex" "$TARGET"
"$JAVAC" --release 11 -Xlint:all -Werror -classpath "$JAR" -d "$WORK/classes" \
  "$ROOT/tools/runtime/com/appcloner/dockpadding/core/DockPaddingMath.java" \
  "$ROOT/tools/runtime/com/appcloner/dockpadding/runtime/DockPaddingRuntime.java" \
  "$ROOT/tools/runtime/com/appcloner/dockpadding/runtime/SignatureCompatibilityRuntime.java"
"$BT/d8" --min-api 28 --lib "$JAR" --output "$WORK/dex" \
  "$WORK/classes/com/appcloner/dockpadding/core/DockPaddingMath.class" \
  "$WORK/classes/com/appcloner/dockpadding/runtime/DockPaddingRuntime.class" \
  "$WORK/classes/com/appcloner/dockpadding/runtime/SignatureCompatibilityRuntime.class"
python3 - "$WORK/dex/classes.dex" "$TARGET/runtime_helper.dex" <<'PY'
import hashlib, json, pathlib, struct, sys
source, target = map(pathlib.Path, sys.argv[1:])
data = source.read_bytes()
assert data[:8] in (b'dex\n035\0', b'dex\n038\0', b'dex\n039\0'), 'unsupported helper DEX'
assert struct.unpack_from('<I', data, 96)[0] == 3, 'helper must define exactly three classes'
target.write_bytes(data)
manifest = {'minApi': 28, 'classes': 3, 'sha256': hashlib.sha256(data).hexdigest(), 'bytes': len(data)}
target.with_suffix('.json').write_text(json.dumps(manifest, indent=2) + '\n')
print(json.dumps(manifest))
PY
