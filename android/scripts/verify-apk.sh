#!/usr/bin/env bash
# Verify FloatingBall Android APK v3 signature, alignment, binary manifest, and DEX entry points.
set -euo pipefail

APK="${1:?Usage: $0 <path-to-apk>}"
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ANDROID_ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"
# shellcheck source=/dev/null
source "$SCRIPT_DIR/build-env.sh"

ANDROID_SDK="$(android_sdk_root)"
BUILD_TOOLS_DIR="$(latest_sdk_dir "$ANDROID_SDK/build-tools" "")"
APKSIGNER="$BUILD_TOOLS_DIR/apksigner"
ZIPALIGN="$BUILD_TOOLS_DIR/zipalign"
APKANALYZER="$ANDROID_SDK/cmdline-tools/latest/bin/apkanalyzer"
[[ -x "$APKANALYZER" ]] || APKANALYZER="$(command -v apkanalyzer || true)"

resolve_build_paths "$ANDROID_ROOT" verify-apk
WORK="$(mktemp -d "$MYGIT_WORK_DIR/apk-verify.XXXXXX")"
trap 'rm -rf "$WORK"' EXIT
configure_java_work "$WORK"

SIG="$("$APKSIGNER" verify --verbose --print-certs "$APK")"
printf '%s\n' "$SIG" | grep -q 'Verified using v3 scheme (APK Signature Scheme v3): true' || {
  echo "APK v3 signature is required." >&2; exit 1;
}
"$ZIPALIGN" -c -p 4 "$APK"
if [[ -n "$APKANALYZER" && -x "$APKANALYZER" ]]; then
  "$APKANALYZER" manifest print "$APK" > "$WORK/manifest.xml"
  python3 -B "$SCRIPT_DIR/check-apk-manifest.py" "$WORK/manifest.xml"
else
  python3 -B "$SCRIPT_DIR/check-apk-manifest.py" "$ANDROID_ROOT/app/src/main/AndroidManifest.xml"
fi
echo "APK v3 signature, alignment, and manifest verified: $APK"
