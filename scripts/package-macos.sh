#!/usr/bin/env bash
# Package a standalone, relocatable, optionally Developer ID signed & notarized
# macOS arm64 release (.dmg + .zip + SHA256SUMS.txt) for FloatingBall.
set -euo pipefail

REPO_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd -P)"
RESOLVER="${REPO_DIR}/scripts/build_output_paths.py"
export PYTHONDONTWRITEBYTECODE=1
# Retain the old explicit resolver option through the guarded resolver wrapper.
if [[ -n "${FLOATINGBALL_BUILD_PATHS:-}" ]]; then
  export MYGIT_BUILD_PATHS_RESOLVER="$FLOATINGBALL_BUILD_PATHS"
fi
umask 077
ADHOC_REQUESTED=0
DEVELOPER_REQUESTED=0

SIGN_MODE="adhoc"          # adhoc | developer-id
DO_NOTARIZE=0
NIX_OUT=""
PREFLIGHT_TASK=""
SOURCE_APP=""
QT_PREFIX=""
SIGN_IDENTITY="${FLOATINGBALL_SIGN_IDENTITY:-}"
SIGN_TEAM="${FLOATINGBALL_SIGN_TEAM:-NP7DKCZ56N}"
NOTARY_PROFILE="${FLOATINGBALL_NOTARY_PROFILE:-}"

while [[ $# -gt 0 ]]; do
  case "$1" in
    --nix-out|--identity|--team|--notary-profile|--preflight-task|--app|--qt-prefix)
      if [[ $# -lt 2 || -z "$2" || "$2" == --* ]]; then
        echo "Missing value for $1" >&2; exit 2
      fi ;;
  esac
  case "$1" in
    --sign)           SIGN_MODE="developer-id"; DEVELOPER_REQUESTED=1; shift ;;
    --adhoc)          SIGN_MODE="adhoc"; ADHOC_REQUESTED=1; shift ;;
    --notarize)       SIGN_MODE="developer-id"; DO_NOTARIZE=1; DEVELOPER_REQUESTED=1; shift ;;
    --nix-out)        NIX_OUT="$2"; shift 2 ;;
    --preflight-task) PREFLIGHT_TASK="$2"; shift 2 ;;
    --app)            SOURCE_APP="$2"; shift 2 ;;
    --qt-prefix)      QT_PREFIX="$2"; shift 2 ;;
    --identity)       SIGN_IDENTITY="$2"; SIGN_MODE="developer-id"; DEVELOPER_REQUESTED=1; shift 2 ;;
    --team)           SIGN_TEAM="$2"; shift 2 ;;
    --notary-profile) NOTARY_PROFILE="$2"; DO_NOTARIZE=1; SIGN_MODE="developer-id"; DEVELOPER_REQUESTED=1; shift 2 ;;
    -h|--help)
      cat <<'EOF'
Usage: scripts/package-macos.sh [options]
  --adhoc                   Ad-hoc sign (default when no Developer ID given)
  --sign                    Sign with Developer ID Application (hardened runtime + timestamp)
  --identity SHA1_OR_NAME   Explicit Developer ID identity (implies --sign)
  --team TEAM_ID            Apple Team ID (default: NP7DKCZ56N)
  --notarize                Submit FloatingBall.app and .dmg to Apple notarytool & staple
  --notary-profile NAME     Keychain profile for xcrun notarytool (or $FLOATINGBALL_NOTARY_PROFILE)
  --nix-out /nix/store/...  Reuse an existing Nix build output instead of running nix build
  --preflight-task NAME     Local ad-hoc preflight; publish to this task's dist/macos
  --app ABSOLUTE_APP        Clean CMake arm64 app (requires --qt-prefix and --preflight-task)
  --qt-prefix ABSOLUTE_SDK  Matching standalone Qt SDK; paired mode never invokes Nix
EOF
      exit 0
      ;;
    *) echo "Unknown argument: $1" >&2; exit 2 ;;
  esac
done

if [[ "$ADHOC_REQUESTED" -eq 1 && "$DEVELOPER_REQUESTED" -eq 1 ]]; then
  echo "--adhoc conflicts with Developer ID signing or notarization options." >&2
  exit 2
fi

if [[ -n "$PREFLIGHT_TASK" && ( ! "$PREFLIGHT_TASK" =~ ^[A-Za-z0-9][A-Za-z0-9_.-]*$ || "$PREFLIGHT_TASK" == "." || "$PREFLIGHT_TASK" == ".." ) ]]; then
  echo "--preflight-task must be one safe directory component." >&2; exit 2
fi
if [[ -n "$PREFLIGHT_TASK" && "$DEVELOPER_REQUESTED" -eq 1 ]]; then
  echo "--preflight-task conflicts with Developer ID signing or notarization flags." >&2; exit 2
fi
if [[ ( -n "$SOURCE_APP" && -z "$QT_PREFIX" ) || ( -z "$SOURCE_APP" && -n "$QT_PREFIX" ) ]]; then
  echo "--app and --qt-prefix must be supplied together." >&2; exit 2
fi
if [[ -n "$SOURCE_APP" && ( -z "$PREFLIGHT_TASK" || -n "$NIX_OUT" ) ]]; then
  echo "--app/--qt-prefix require --preflight-task and conflict with --nix-out." >&2; exit 2
fi
BUILD_TASK="${PREFLIGHT_TASK:-release-macos}"

if [[ "$(uname -s)" != "Darwin" ]]; then
  echo "scripts/package-macos.sh must run on macOS." >&2
  exit 1
fi

# A failed resolver must never inherit roots from an earlier invocation.
unset MYGIT_WORK_DIR MYGIT_DIST_DIR
exports="$(python3 -B "$RESOLVER" --task "$BUILD_TASK")"
eval "$exports"
: "${MYGIT_WORK_DIR:?Missing fresh work root}" "${MYGIT_DIST_DIR:?Missing fresh dist root}"
python3 -B - "$REPO_DIR/scripts" "$BUILD_TASK" "$MYGIT_WORK_DIR" "$MYGIT_DIST_DIR" "$PREFLIGHT_TASK" <<'PY'
import sys
sys.path.insert(0, sys.argv[1])
from build_output_paths import BuildPaths
paths = BuildPaths(sys.argv[2])
for value in sys.argv[3:5]:
    paths.mkdir(value)
if sys.argv[5]:
    paths.mkdir(paths.paths['dist'] / 'macos')
PY
if [[ -n "$PREFLIGHT_TASK" ]]; then MYGIT_DIST_DIR="${MYGIT_DIST_DIR}/macos"; fi

VERSION="$(sed -n 's/^project(FloatingBall VERSION \([0-9][0-9.]*\).*/\1/p' "$REPO_DIR/CMakeLists.txt" | head -n 1)"
if [[ -z "$VERSION" ]]; then
  echo "Failed to determine version from CMakeLists.txt" >&2
  exit 1
fi

if [[ "$SIGN_MODE" == "developer-id" && -z "$SIGN_IDENTITY" ]]; then
  SIGN_IDENTITY="$(security find-identity -v -p codesigning | awk -v team="($SIGN_TEAM)" '
    /Developer ID Application:/ && index($0, team) { print $2; exit }
  ')"
  if [[ -z "$SIGN_IDENTITY" ]]; then
    echo "No Developer ID Application certificate found for team $SIGN_TEAM" >&2
    exit 1
  fi
fi

if [[ "$DO_NOTARIZE" -eq 1 && -z "$NOTARY_PROFILE" ]]; then
  echo "Set --notary-profile or FLOATINGBALL_NOTARY_PROFILE for Apple notarization." >&2
  exit 1
fi

if [[ -n "$SOURCE_APP" ]]; then
  python3 -B "${REPO_DIR}/scripts/relocate-macos-bundle.py" --validate-source "$SOURCE_APP" "$QT_PREFIX"
  if [[ "$(/usr/libexec/PlistBuddy -c 'Print :CFBundleShortVersionString' "$SOURCE_APP/Contents/Info.plist")" != "$VERSION" ]]; then
    echo "Source app version does not match FloatingBall $VERSION." >&2; exit 1
  fi
elif [[ -z "$NIX_OUT" ]]; then
  echo "==> Building FloatingBall ${VERSION} for macOS arm64 via Nix..."
  NIX_OUT="$(nix build --no-link --print-out-paths "path:${REPO_DIR}")"
fi

# Resolve Qt plugin prefixes directly from the pinned flake nixpkgs.
if [[ -z "$SOURCE_APP" ]]; then
  echo "==> Using Nix build: $NIX_OUT"
  NIXPKGS_REV="$(python3 -c 'import json,sys; d=json.load(open(sys.argv[1])); print(d["nodes"]["nixpkgs"]["locked"]["rev"])' "$REPO_DIR/flake.lock")"
  QT_BASE_OUT="$(nix build --no-link --print-out-paths "github:NixOS/nixpkgs/${NIXPKGS_REV}#qt6.qtbase")"
  QT_IMG_OUT="$(nix build --no-link --print-out-paths "github:NixOS/nixpkgs/${NIXPKGS_REV}#qt6.qtimageformats")"
fi

STAGE_RUN="$(mktemp -d "${MYGIT_WORK_DIR}/stage-v${VERSION}.XXXXXX")"
WORK_STAGE="${STAGE_RUN}/bundle.noindex"
mkdir "$WORK_STAGE"
OUT_DIR="$(mktemp -d "${MYGIT_DIST_DIR}/release-v${VERSION}-run.XXXXXX")"
PUBLISHED_DIR="${MYGIT_DIST_DIR}/release-v${VERSION}"

APP="${WORK_STAGE}/FloatingBall.app"
ditto "${SOURCE_APP:-${NIX_OUT}/Applications/FloatingBall.app}" "$APP"
python3 -B "${REPO_DIR}/scripts/package_security.py" bundle "$APP"
# Do not traverse framework version symlinks when adjusting staged permissions.
find "$APP" ! -type l -exec chmod u+w {} +
python3 -B "${REPO_DIR}/scripts/package_security.py" bundle "$APP" Contents/MacOS Contents/Resources Contents/PlugIns Contents/Frameworks

# Replace Nix wrapper with the real Mach-O executable.
if [[ -f "${APP}/Contents/MacOS/.FloatingBall-wrapped" ]]; then
  rm -f "${APP}/Contents/MacOS/FloatingBall"
  mv "${APP}/Contents/MacOS/.FloatingBall-wrapped" "${APP}/Contents/MacOS/FloatingBall"
fi
chmod 755 "${APP}/Contents/MacOS/FloatingBall"

# Copy license notice into Resources.
mkdir -p "${APP}/Contents/Resources" "${APP}/Contents/PlugIns"
cp -f "${REPO_DIR}/LICENSE" "${APP}/Contents/Resources/LICENSE"

# Deploy required Qt6 plugins and write qt.conf.
if [[ -n "$SOURCE_APP" ]]; then
  # The SDK's deployment tool selects matching release plugins/frameworks.
  # It must not sign: relocation and our existing signing step follow deployment.
  env -i PATH="/usr/bin:/bin" HOME="$HOME" TMPDIR="$TMPDIR" \
    "${QT_PREFIX}/bin/macdeployqt" "$APP" -no-codesign -no-strip -always-overwrite
  python3 -B "${REPO_DIR}/scripts/package_security.py" bundle "$APP" Contents/PlugIns/platforms
  # macdeployqt includes Cocoa by default. The standalone smoke test uses QPA offscreen.
  cp "${QT_PREFIX}/plugins/platforms/libqoffscreen.dylib" "${APP}/Contents/PlugIns/platforms/"
else
  for qt_root in "$QT_BASE_OUT" "$QT_IMG_OUT"; do
    for cat in platforms imageformats styles tls networkinformation iconengines; do
      src_dir="${qt_root}/lib/qt-6/plugins/${cat}"
      if [[ -d "$src_dir" ]]; then
        mkdir -p "${APP}/Contents/PlugIns/${cat}"
        cp -R "${src_dir}/." "${APP}/Contents/PlugIns/${cat}/"
        python3 -B "${REPO_DIR}/scripts/package_security.py" bundle "$APP"
        find "${APP}/Contents/PlugIns" ! -type l -exec chmod u+w {} +
      fi
    done
  done
fi
python3 -B "${REPO_DIR}/scripts/package_security.py" bundle "$APP"
find "${APP}/Contents/PlugIns" ! -type l -exec chmod u+w {} +
for unused in "${APP}/Contents/PlugIns/platforms"/libq*.dylib; do
  base="$(basename "$unused")"
  case "$base" in
    libqcocoa.dylib|libqoffscreen.dylib|libqminimal.dylib) ;;
    *) rm -f "$unused" ;;
  esac
done
printf '[Paths]\nPlugins=PlugIns\n' > "${APP}/Contents/Resources/qt.conf"

echo "==> Relocating Mach-O dependencies into FloatingBall.app/Contents/Frameworks..."
if [[ -n "$SOURCE_APP" ]]; then
  python3 -B "${REPO_DIR}/scripts/relocate-macos-bundle.py" --standalone "$APP"
else
  python3 -B "${REPO_DIR}/scripts/relocate-macos-bundle.py" "$APP"
fi
for runtime in "${APP}/Contents/Frameworks/QtNetwork.framework/QtNetwork" \
               "${APP}/Contents/PlugIns/tls/libqsecuretransportbackend.dylib"; do
  [[ -s "$runtime" && -f "$runtime" ]] || {
    echo "Missing or empty TLS runtime: $runtime" >&2; exit 1
  }
  lipo -verify_arch arm64 "$runtime"
done

sign_bundle() {
  local target_app="$1"
  if [[ "$SIGN_MODE" == "developer-id" ]]; then
    echo "==> Signing FloatingBall.app bottom-up with Developer ID (${SIGN_IDENTITY})..."
    python3 - "$target_app" "$SIGN_IDENTITY" "$SIGN_TEAM" "$REPO_DIR/scripts" <<'PY'
import pathlib, subprocess, sys, time
sys.path.insert(0, sys.argv[4])
from package_security import MACHO_MAGIC, verify_developer_signature
root = pathlib.Path(sys.argv[1]).resolve()
ident, team = sys.argv[2], sys.argv[3]
magic = MACHO_MAGIC
code, bundles = [], []
for p in root.rglob('*'):
    if p.is_symlink():
        continue
    if p.is_dir() and p.suffix in ('.app', '.framework', '.bundle', '.xpc'):
        if (p / 'Contents/MacOS').is_dir() or (p / 'Versions').is_dir():
            bundles.append(p)
    if p.is_file():
        with p.open('rb') as f:
            if f.read(4) in magic:
                code.append(p)
objects = sorted(set(code + bundles + [root]), key=lambda p: (-len(p.parts), str(p)))
for obj in objects:
    cmd = ['/usr/bin/codesign', '--force', '--sign', ident, '--timestamp', '--options', 'runtime', str(obj)]
    for attempt in range(3):
        r = subprocess.run(cmd, capture_output=True, text=True)
        if r.returncode == 0:
            break
        if 'timestamp service is not available' not in r.stderr or attempt == 2:
            print(r.stderr, file=sys.stderr)
            r.check_returncode()
        time.sleep(5 * (attempt + 1))
subprocess.run(['/usr/bin/codesign', '--verify', '--deep', '--strict', str(root)], check=True)
verify_developer_signature(root, team)
print(f'Signed and verified {len(objects)} code objects (Team {team})')
PY
  else
    echo "==> Ad-hoc signing FloatingBall.app (local test mode; pass --sign for Developer ID)..."
    /usr/bin/codesign --force --deep --sign - "$target_app"
    /usr/bin/codesign --verify --deep --strict "$target_app"
  fi
}

# The stage itself stays private. Installed bundle resources must be usable by every account.
find "$APP" ! -type l -exec chmod a+rX {} +
sign_bundle "$APP"

echo "==> Smoke-testing relocated standalone FloatingBall.app..."
env -i PATH="/usr/bin:/bin" HOME="${WORK_STAGE}/smoke-home" QT_QPA_PLATFORM=offscreen \
  "${APP}/Contents/MacOS/FloatingBall" --help
if [[ -n "$SOURCE_APP" ]]; then
  python3 -B "${REPO_DIR}/scripts/package_security.py" no-nix "$APP"
fi

if [[ "$DO_NOTARIZE" -eq 1 ]]; then
  SUBMISSION_ZIP="${WORK_STAGE}/FloatingBall-notary-submit.zip"
  ditto -c -k --norsrc --noextattr --noacl --keepParent "$APP" "$SUBMISSION_ZIP"
  echo "==> Submitting FloatingBall.app to Apple notarytool (profile: ${NOTARY_PROFILE})..."
  xcrun notarytool submit "$SUBMISSION_ZIP" --keychain-profile "$NOTARY_PROFILE" --wait
  xcrun stapler staple "$APP"
  xcrun stapler validate "$APP"
  spctl --assess --type execute --verbose=2 "$APP"
fi

DMG_PATH="${OUT_DIR}/FloatingBall-${VERSION}-macos-arm64.dmg"
ZIP_PATH="${OUT_DIR}/FloatingBall-${VERSION}-macos-arm64.zip"

DMG_STAGE="${WORK_STAGE}/dmg-root"
mkdir -p "$DMG_STAGE"
ditto "$APP" "${DMG_STAGE}/FloatingBall.app"
ln -s /Applications "${DMG_STAGE}/Applications"

echo "==> Creating DMG: ${DMG_PATH}..."
hdiutil create -volname "FloatingBall ${VERSION}" -srcfolder "$DMG_STAGE" -ov -format UDZO "$DMG_PATH"

if [[ "$SIGN_MODE" == "developer-id" ]]; then
  /usr/bin/codesign --force --sign "$SIGN_IDENTITY" --timestamp "$DMG_PATH"
  python3 -B - "$REPO_DIR/scripts" "$DMG_PATH" "$SIGN_TEAM" <<'PY'
import sys
sys.path.insert(0, sys.argv[1])
from package_security import verify_developer_signature
verify_developer_signature(sys.argv[2], sys.argv[3])
PY
  if [[ "$DO_NOTARIZE" -eq 1 ]]; then
    echo "==> Submitting DMG to Apple notarytool..."
    xcrun notarytool submit "$DMG_PATH" --keychain-profile "$NOTARY_PROFILE" --wait
    xcrun stapler staple "$DMG_PATH"
    xcrun stapler validate "$DMG_PATH"
    spctl --assess --type open --context context:primary-signature --verbose=2 "$DMG_PATH"
  fi
fi

echo "==> Creating ZIP (for Homebrew / direct download): ${ZIP_PATH}..."
ditto -c -k --norsrc --noextattr --noacl --keepParent "$APP" "$ZIP_PATH"

(
  cd "$OUT_DIR"
  shasum -a 256 "$(basename "$DMG_PATH")" "$(basename "$ZIP_PATH")" > SHA256SUMS.txt
)

if [[ -n "$PREFLIGHT_TASK" ]]; then
  python3 -B "${REPO_DIR}/scripts/package_security.py" publish --task "$BUILD_TASK" "$OUT_DIR" "$PUBLISHED_DIR"
else
  python3 -B "${REPO_DIR}/scripts/package_security.py" publish "$OUT_DIR" "$PUBLISHED_DIR"
fi
echo "==> macOS release artifacts ready in: ${PUBLISHED_DIR}"
cat "${OUT_DIR}/SHA256SUMS.txt"
