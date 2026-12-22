#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
CMAKE="${CMAKE:-/Applications/DevEco-Studio.app/Contents/sdk/default/openharmony/native/build-tools/cmake/bin/cmake}"
[[ -x "$CMAKE" ]] || CMAKE="$(command -v cmake)"
NINJA="${NINJA:-/Applications/DevEco-Studio.app/Contents/sdk/default/openharmony/native/build-tools/cmake/bin/ninja}"
[[ -x "$NINJA" ]] || NINJA="$(command -v ninja)"
"$CMAKE" -S "$ROOT/tools/native_cli_runner" -B "$ROOT/.build/desktop" -G Ninja -DCMAKE_MAKE_PROGRAM="$NINJA" -DCMAKE_BUILD_TYPE=Release
"$CMAKE" --build "$ROOT/.build/desktop" --parallel 4
cp "$ROOT/.build/desktop/native_cli_runner" "$ROOT/.build/native_cli"
