#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ANDROID_ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"
# shellcheck source=/dev/null
source "$SCRIPT_DIR/build-env.sh"

ANDROID_SDK="$(android_sdk_root || true)"
DEPLOY=0
SET_HOME=0
SERIAL=""
RELEASE_ADHOC=0

while [[ $# -gt 0 ]]; do
  case "$1" in
    --release-adhoc) RELEASE_ADHOC=1; shift ;;
    --deploy) DEPLOY=1; shift ;;
    --set-home) SET_HOME=1; shift ;;
    --serial|-s) SERIAL="${2:?Missing serial}"; shift 2 ;;
    --sdk) ANDROID_SDK="$2"; shift 2 ;;
    -h|--help)
      echo "Usage: $0 [--release-adhoc | --deploy [--set-home] [--serial <id>]] [--sdk <sdk-dir>]"
      exit 0
      ;;
    *) echo "Unknown arg: $1" >&2; exit 2 ;;
  esac
done

if (( RELEASE_ADHOC && (DEPLOY || SET_HOME || ${#SERIAL} > 0) )); then
  echo "--release-adhoc cannot be combined with device options." >&2
  exit 2
fi

BUILD_TOOLS_DIR="$(latest_sdk_dir "$ANDROID_SDK/build-tools" "")"
PLATFORM_DIR="$(latest_sdk_dir "$ANDROID_SDK/platforms" android-)"
PLATFORM_JAR="$PLATFORM_DIR/android.jar"
ADB="$ANDROID_SDK/platform-tools/adb"

AAPT2="$BUILD_TOOLS_DIR/aapt2"
D8="$BUILD_TOOLS_DIR/d8"
ZIPALIGN="$BUILD_TOOLS_DIR/zipalign"
APKSIGNER="$BUILD_TOOLS_DIR/apksigner"

for tool in "$AAPT2" "$D8" "$ZIPALIGN" "$APKSIGNER" "$PLATFORM_JAR"; do
  [[ -e "$tool" ]] || { echo "ERROR: Missing Android SDK tool: $tool" >&2; exit 1; }
done

resolve_build_paths "$ANDROID_ROOT" dev
WORK="$(mktemp -d "$MYGIT_WORK_DIR/apk-build.XXXXXX")"
trap 'rm -f "$WORK/new.keystore" "$WORK/adhoc.keystore"' EXIT
configure_java_work "$WORK"
RES_OUT="$WORK/res-flat"
GEN_SRC="$WORK/gen-src"
CLASSES="$WORK/classes"
DEX_OUT="$WORK/dex"
mkdir -p "$RES_OUT" "$GEN_SRC" "$CLASSES" "$DEX_OUT" "$MYGIT_CACHE_DIR" "$MYGIT_DIST_DIR"

APP_MAIN="$ANDROID_ROOT/app/src/main"
VERSION="$(tr -d '[:space:]' < "$ANDROID_ROOT/VERSION")"
UNSIGNED_APK="$WORK/floatingball-unsigned.apk"
ALIGNED_APK="$WORK/floatingball-aligned.apk"
FINAL_APK="$MYGIT_DIST_DIR/floatingball-android-${VERSION}-debug.apk"
KEYSTORE="$MYGIT_CACHE_DIR/floatingball-android-debug.keystore"
D8_MODE=--debug
KEY_ALIAS=floatingballdebug
if (( RELEASE_ADHOC )); then
  FINAL_APK="$MYGIT_DIST_DIR/floatingball-android-${VERSION}-release-adhoc.apk"
  KEYSTORE="$WORK/adhoc.keystore"
  KEY_ALIAS=floatingballadhoc
  D8_MODE=--release
fi

echo "[1/5] Compiling Android resources..."
"$AAPT2" compile --dir "$APP_MAIN/res" -o "$RES_OUT/res.zip"
"$AAPT2" link \
  -I "$PLATFORM_JAR" \
  --manifest "$APP_MAIN/AndroidManifest.xml" \
  --java "$GEN_SRC" \
  -o "$UNSIGNED_APK" \
  "$RES_OUT/res.zip"

echo "[2/5] Compiling Java sources..."
JAVA_FILES=()
while IFS= read -r -d '' f; do
  JAVA_FILES+=("$f")
done < <(find "$APP_MAIN/java" "$GEN_SRC" -name '*.java' -print0)

javac \
  -source 11 -target 11 \
  -Xlint:-options -Xlint:-deprecation \
  -cp "$PLATFORM_JAR" \
  -d "$CLASSES" \
  "${JAVA_FILES[@]}"

echo "[3/5] Converting bytecode to DEX..."
CLASS_FILES=()
while IFS= read -r -d '' f; do
  CLASS_FILES+=("$f")
done < <(find "$CLASSES" -name '*.class' -print0)
"$D8" "$D8_MODE" --min-api 31 --lib "$PLATFORM_JAR" --output "$DEX_OUT" "${CLASS_FILES[@]}"

echo "[4/5] Packaging, aligning, and signing APK..."
package_dex "$UNSIGNED_APK" "$DEX_OUT"
"$ZIPALIGN" -f -p 4 "$UNSIGNED_APK" "$ALIGNED_APK"

if (( RELEASE_ADHOC )); then
  keytool -genkeypair \
    -keystore "$KEYSTORE" -storepass android -keypass android \
    -alias "$KEY_ALIAS" -keyalg RSA -keysize 2048 -validity 7 \
    -dname "CN=FloatingBall Android Ad Hoc,O=FloatingBall,C=US" >/dev/null 2>&1
elif [[ ! -f "$KEYSTORE" ]]; then
  keytool -genkeypair -v \
    -keystore "$WORK/new.keystore" \
    -storepass android -keypass android \
    -alias "$KEY_ALIAS" \
    -keyalg RSA -keysize 2048 -validity 10000 \
    -dname "CN=FloatingBall Android Debug,O=FloatingBall,C=US" >/dev/null 2>&1
  publish_signing_key "$WORK/new.keystore" "$KEYSTORE" || { echo "Unable to publish debug key." >&2; exit 1; }
fi

"$APKSIGNER" sign \
  --ks "$KEYSTORE" \
  --ks-pass pass:android \
  --key-pass pass:android \
  --ks-key-alias "$KEY_ALIAS" \
  --v3-signing-enabled true \
  --out "$WORK/signed.apk" \
  "$ALIGNED_APK"

publish_apk "$WORK/signed.apk" "$FINAL_APK"
echo "[5/5] Built signed APK: $FINAL_APK"

if (( ! DEPLOY )); then
  exit 0
fi

adb_dev() {
  if [[ -n "$SERIAL" ]]; then "$ADB" -s "$SERIAL" "$@"; else "$ADB" "$@"; fi
}

echo "[Deploy] Installing FloatingBall Android v${VERSION}..."
adb_dev install -r "$FINAL_APK"
echo "[Deploy] Granting persistent permissions (Overlay, UsageStats, WriteSettings, Notifications)..."
adb_dev shell appops set com.keithxc.floatingball GET_USAGE_STATS allow
adb_dev shell appops set com.keithxc.floatingball SYSTEM_ALERT_WINDOW allow
adb_dev shell appops set com.keithxc.floatingball WRITE_SETTINGS allow
adb_dev shell pm grant com.keithxc.floatingball android.permission.POST_NOTIFICATIONS >/dev/null 2>&1 || true

echo "[Deploy] Safely enabling FloatingBall AccessibilityService (preserving existing services)..."
SVC="com.keithxc.floatingball/com.keithxc.floatingball.orb.FloatingBallAccessibilityService"
EXISTING="$(adb_dev shell settings get secure enabled_accessibility_services | tr -d '\r\n')"
if [[ "$EXISTING" == "null" || -z "$EXISTING" ]]; then
  NEW_SVCS="$SVC"
elif [[ ":$EXISTING:" == *":$SVC:"* ]]; then
  NEW_SVCS="$EXISTING"
else
  NEW_SVCS="${EXISTING}:${SVC}"
fi
adb_dev shell settings put secure enabled_accessibility_services "$NEW_SVCS"
adb_dev shell settings put secure accessibility_enabled 1

if (( SET_HOME )); then
  echo "[Deploy] Setting FloatingBall as default Home..."
  adb_dev shell cmd role add-role-holder android.app.role.HOME com.keithxc.floatingball
  adb_dev shell input keyevent 3
fi
echo "[Deploy] Done!"
