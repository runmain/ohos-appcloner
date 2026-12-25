#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
STUDIO="${DEVECO_STUDIO_HOME:-/Applications/DevEco-Studio.app/Contents}"
NODE="${NODE:-$STUDIO/tools/node/bin/node}"
HVIGOR="${HVIGOR:-$STUDIO/tools/hvigor/hvigor/bin/hvigor.js}"
OHPM="${OHPM:-$STUDIO/tools/ohpm/bin/ohpm}"
PLUGIN="${HVIGOR_OHOS_PLUGIN:-$STUDIO/tools/hvigor/hvigor-ohos-plugin}"
export NODE_HOME="$(dirname "$NODE")"
export PATH="$NODE_HOME:$STUDIO/tools/ohpm/bin:$PATH"
export DEVECO_SDK_HOME="${DEVECO_SDK_HOME:-$STUDIO/sdk}"
cd "$ROOT"
# Resolve the bundled, SDK-matched build plugin without installing global packages.
mkdir -p "$ROOT/.build/hvigor-node-modules/@ohos"
ln -sfn "$PLUGIN" "$ROOT/.build/hvigor-node-modules/@ohos/hvigor-ohos-plugin"
ln -sfn "$(cd "$(dirname "$HVIGOR")/.." && pwd)" "$ROOT/.build/hvigor-node-modules/@ohos/hvigor"
export NODE_PATH="$ROOT/.build/hvigor-node-modules${NODE_PATH:+:$NODE_PATH}"
BUILD_MODE="${BUILD_MODE:-debug}"
"$OHPM" install --all
"$NODE" "$HVIGOR" --mode module -p product=default -p module=entry@default -p "buildMode=$BUILD_MODE" assembleHap --no-daemon
