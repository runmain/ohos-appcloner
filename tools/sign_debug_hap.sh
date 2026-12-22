#!/usr/bin/env bash
# Emulator-only SDK test signing. Never reads user signing material.
set -euo pipefail
umask 077
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
STUDIO="${DEVECO_STUDIO_HOME:-/Applications/DevEco-Studio.app/Contents}"
SDK="${OHOS_SDK_HOME:-$STUDIO/sdk/default/openharmony}"
JDK="${JAVA_HOME:-$STUDIO/jbr/Contents/Home}"
INPUT="${1:-$ROOT/entry/build/default/outputs/default/entry-default-unsigned.hap}"
OUTPUT="${2:-$ROOT/.build/evidence/ohos/phase1-signed.hap}"
TARGET="${HDC_TARGET:-127.0.0.1:5555}"
: "${SDK_TEST_PASSWORD:?Set the bundled public SDK test keystore password in the environment}"
DIR="$ROOT/.build/hap-signing"
mkdir -p "$DIR" "$(dirname "$OUTPUT")"
KEYSTORE="$SDK/toolchains/lib/OpenHarmony.p12"
KEYTOOL="$JDK/bin/keytool"
SIGN_TOOL="$SDK/toolchains/lib/hap-sign-tool.jar"
for name in ca root; do
  case "$name" in
    ca) alias='openharmony application ca' ;;
    root) alias='openharmony application root ca' ;;
  esac
  "$KEYTOOL" -exportcert -rfc -alias "$alias" -keystore "$KEYSTORE" -storepass "$SDK_TEST_PASSWORD" > "$DIR/$name.pem"
done
"$SDK/toolchains/hdc" -t "$TARGET" shell bm get -u > "$DIR/device.txt"
python3 - "$SDK" "$DIR" <<'PY'
import json,re,sys,time
from pathlib import Path
sdk,directory=map(Path,sys.argv[1:])
profile=json.loads((sdk/'toolchains/lib/UnsgnedDebugProfileTemplate.json').read_text())
profile['bundle-info']['bundle-name']='com.liuliu.cloner'
# The keystore entry holds a self-signed placeholder. The SDK template supplies
# the CA-issued certificate for the same public key, required by HAP signing.
(directory/'release.pem').write_text(profile['bundle-info']['development-certificate'])
now=int(time.time())
profile['validity']={'not-before':now-86400,'not-after':now+30*86400}
udid=re.search(r'\b[A-Fa-f0-9]{56,128}\b',(directory/'device.txt').read_text())
if not udid:raise SystemExit('Emulator UDID is unavailable')
profile['debug-info']['device-ids']=[udid.group(0)]
profile['acls']['allowed-acls']=[]
profile['permissions']['restricted-permissions']=[]
(directory/'profile.json').write_text(json.dumps(profile,indent=2))
PY
cat "$DIR/release.pem" "$DIR/ca.pem" "$DIR/root.pem" > "$DIR/application-chain.pem"
"$JDK/bin/java" -jar "$SIGN_TOOL" sign-profile -mode localSign \
  -keyAlias 'openharmony application profile debug' -keyPwd "$SDK_TEST_PASSWORD" \
  -profileCertFile "$SDK/toolchains/lib/OpenHarmonyProfileDebug.pem" -inFile "$DIR/profile.json" \
  -signAlg SHA256withECDSA -keystoreFile "$KEYSTORE" -keystorePwd "$SDK_TEST_PASSWORD" -outFile "$DIR/profile.p7b"
"$JDK/bin/java" -jar "$SIGN_TOOL" sign-app -mode localSign \
  -keyAlias 'openharmony application release' -keyPwd "$SDK_TEST_PASSWORD" -appCertFile "$DIR/application-chain.pem" \
  -profileFile "$DIR/profile.p7b" -inFile "$INPUT" -signAlg SHA256withECDSA \
  -keystoreFile "$KEYSTORE" -keystorePwd "$SDK_TEST_PASSWORD" -outFile "$OUTPUT" -compatibleVersion 26
"$JDK/bin/java" -jar "$SIGN_TOOL" verify-app -inFile "$OUTPUT" -outCertChain "$DIR/verified-chain.cer" -outProfile "$DIR/verified-profile.p7b"
python3 - "$OUTPUT" <<'PY'
import hashlib,json,sys
from pathlib import Path
p=Path(sys.argv[1]);h=hashlib.sha256()
with p.open('rb') as f:
 while b:=f.read(1048576):h.update(b)
print(json.dumps({'hap':str(p.resolve()),'size':p.stat().st_size,'sha256':h.hexdigest()}))
PY
