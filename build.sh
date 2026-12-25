#!/bin/sh
set -eu

ROOT="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"
BUNDLE_NAME="com.liuliu.cloner"
ABILITY_NAME="EntryAbility"
BUILD_MODE="debug"
DEPLOY=0
SKIP_BUILD=0
LAUNCH=1
TARGET="${HDC_TARGET:-}"

usage() {
  cat <<'EOF'
Usage: sh build.sh [options]

Options:
  --deploy             Build (unless --skip-build) and install HAP to connected HarmonyOS device
  --target, -t <id>    Specify hdc target device ID (default: auto-select USB phone, then emulator)
  --release            Build in release mode (default: debug)
  --debug              Build in debug mode
  --skip-build         Skip hvigor build and deploy existing HAP artifact
  --no-launch          Install without launching EntryAbility
  -h, --help           Show this help message
EOF
}

while [ "$#" -gt 0 ]; do
  case "$1" in
    --deploy)
      DEPLOY=1
      ;;
    --target|-t)
      if [ "$#" -lt 2 ]; then
        echo "Error: $1 requires a device ID." >&2
        exit 1
      fi
      shift
      TARGET="$1"
      ;;
    --target=*)
      TARGET="${1#--target=}"
      ;;
    --release)
      BUILD_MODE="release"
      ;;
    --debug)
      BUILD_MODE="debug"
      ;;
    --skip-build)
      SKIP_BUILD=1
      ;;
    --no-launch)
      LAUNCH=0
      ;;
    -h|--help)
      usage
      exit 0
      ;;
    *)
      echo "Error: unknown option: $1" >&2
      usage >&2
      exit 1
      ;;
  esac
  shift
done

find_hdc() {
  if [ -n "${HDC_BIN:-}" ] && [ -x "$HDC_BIN" ]; then
    printf '%s\n' "$HDC_BIN"
    return 0
  fi
  if command -v hdc >/dev/null 2>&1; then
    command -v hdc
    return 0
  fi
  STUDIO="${DEVECO_STUDIO_HOME:-/Applications/DevEco-Studio.app/Contents}"
  for candidate in \
    "${OHOS_SDK_HOME:-}/toolchains/hdc" \
    "$STUDIO/sdk/default/openharmony/toolchains/hdc" \
    "$HOME/Library/OpenHarmony/Sdk/toolchains/hdc" \
    "$HOME/OpenHarmony/Sdk/toolchains/hdc"; do
    if [ -n "$candidate" ] && [ -x "$candidate" ]; then
      printf '%s\n' "$candidate"
      return 0
    fi
  done
  return 1
}

select_target() {
  hdc_bin="$1"
  targets_raw="$("$hdc_bin" list targets -v 2>/dev/null | tr -d '\r' || true)"

  usb_targets="$(printf '%s\n' "$targets_raw" | awk '$3 == "Connected" && $2 == "USB" { print $1 }')"
  all_targets="$(printf '%s\n' "$targets_raw" | awk '$3 == "Connected" { print $1 }')"

  usb_count=0
  if [ -n "$usb_targets" ]; then
    usb_count="$(printf '%s\n' "$usb_targets" | wc -l | awk '{ print $1 }')"
  fi
  all_count=0
  if [ -n "$all_targets" ]; then
    all_count="$(printf '%s\n' "$all_targets" | wc -l | awk '{ print $1 }')"
  fi

  if [ "$usb_count" -eq 1 ]; then
    printf '%s\n' "$usb_targets"
    return 0
  fi
  if [ "$usb_count" -gt 1 ]; then
    echo "Error: multiple USB HarmonyOS devices connected. Specify one with --target <id>:" >&2
    printf '%s\n' "$usb_targets" >&2
    return 1
  fi
  if [ "$all_count" -eq 1 ]; then
    printf '%s\n' "$all_targets"
    return 0
  fi
  if [ "$all_count" -gt 1 ]; then
    echo "Error: multiple HarmonyOS targets connected. Specify one with --target <id>:" >&2
    printf '%s\n' "$all_targets" >&2
    return 1
  fi
  echo "Error: no connected HarmonyOS device found via hdc." >&2
  return 1
}

if [ "$SKIP_BUILD" -eq 0 ]; then
  echo "==> Building HarmonyOS HAP (mode: $BUILD_MODE)..."
  BUILD_MODE="$BUILD_MODE" bash "$ROOT/tools/build_hap.sh"
fi

OUTPUT_DIR="$ROOT/entry/build/default/outputs/default"
SIGNED_HAP="$OUTPUT_DIR/entry-default-signed.hap"
UNSIGNED_HAP="$OUTPUT_DIR/entry-default-unsigned.hap"

if [ -f "$SIGNED_HAP" ]; then
  HAP_PATH="$SIGNED_HAP"
  IS_SIGNED=1
elif [ -f "$UNSIGNED_HAP" ]; then
  HAP_PATH="$UNSIGNED_HAP"
  IS_SIGNED=0
else
  echo "Error: no HAP artifact found in $OUTPUT_DIR" >&2
  exit 1
fi

echo "==> HAP ready: $HAP_PATH"

if [ "$DEPLOY" -eq 0 ]; then
  exit 0
fi

HDC="$(find_hdc)" || {
  echo "Error: hdc tool not found. Set HDC_BIN or DEVECO_STUDIO_HOME." >&2
  exit 1
}

if [ -z "$TARGET" ]; then
  TARGET="$(select_target "$HDC")" || exit 1
fi

MODEL="$("$HDC" -t "$TARGET" shell "param get const.product.name" 2>/dev/null | tr -d '\r' | head -n 1 | awk '{$1=$1; print}' || true)"
API_VER="$("$HDC" -t "$TARGET" shell "param get const.ohos.apiversion" 2>/dev/null | tr -d '\r' | head -n 1 | awk '{$1=$1; print}' || true)"
echo "==> Deploying to target: $TARGET (${MODEL:-unknown}, API ${API_VER:-?})"

if [ "$IS_SIGNED" -eq 0 ]; then
  case "$TARGET" in
    127.0.0.1:*|localhost:*)
      echo "Note: installing unsigned HAP to local emulator ($TARGET)."
      ;;
    *)
      echo "Error: physical HarmonyOS device ($TARGET) requires a signed HAP, but only unsigned HAP was built:" >&2
      echo "  $UNSIGNED_HAP" >&2
      echo "" >&2
      echo "Configure automatic signing in DevEco Studio first:" >&2
      echo "  1. Open $ROOT in DevEco Studio" >&2
      echo "  2. File -> Project Structure -> Signing Configs -> Automatically generate signature" >&2
      echo "  3. Re-run: sh build.sh --deploy" >&2
      exit 2
      ;;
  esac
fi

INSTALL_OUT="$("$HDC" -t "$TARGET" install -r "$HAP_PATH" 2>&1)" || {
  printf '%s\n' "$INSTALL_OUT" >&2
  exit 1
}
printf '%s\n' "$INSTALL_OUT"
case "$INSTALL_OUT" in
  *"install bundle successfully"*) ;;
  *)
    echo "Error: hdc install did not report success." >&2
    exit 1
    ;;
esac

if [ "$LAUNCH" -eq 1 ]; then
  echo "==> Launching $BUNDLE_NAME/$ABILITY_NAME..."
  "$HDC" -t "$TARGET" shell "aa force-stop $BUNDLE_NAME" >/dev/null 2>&1 || true
  "$HDC" -t "$TARGET" shell "aa start -a $ABILITY_NAME -b $BUNDLE_NAME"
fi

echo "==> Deploy succeeded on $TARGET."
