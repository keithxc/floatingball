#!/usr/bin/env bash
# Shared build-path and Android SDK helpers for floatingball/android.
resolve_build_paths() {
  local android_root="$1" default_task="$2" repo_root resolver base exports
  repo_root="$(cd "$android_root/.." && pwd)"
  resolver="$(dirname "$repo_root")/tools/build-paths.py"
  if [[ -f "$resolver" ]]; then
    exports="$(python3 -B "$resolver" --project floatingball --checkout "$repo_root" \
      --task "${FLOATINGBALL_ANDROID_TASK:-android-$default_task}" --shell)" || return 1
    eval "$exports"
  else
    base="${FLOATINGBALL_ANDROID_BUILD_ROOT:-${TMPDIR:-/tmp}/floatingball-android-build}"
    MYGIT_WORK_DIR="$base/work" MYGIT_LOGS_DIR="$base/logs"
    MYGIT_CACHE_DIR="$base/cache" MYGIT_DIST_DIR="$base/dist"
    export MYGIT_EVIDENCE_DIR="$base/evidence"
  fi
  mkdir -p "$MYGIT_WORK_DIR" "$MYGIT_LOGS_DIR" "$MYGIT_CACHE_DIR" "$MYGIT_DIST_DIR" "$MYGIT_EVIDENCE_DIR"
}

configure_java_work() {
  local work="$1"
  mkdir -p "$work/tmp" "$work/home" "$work/cache"
  export TMPDIR="$work/tmp" TMP="$work/tmp" TEMP="$work/tmp" XDG_CACHE_HOME="$work/cache"
  unset _JAVA_OPTIONS JDK_JAVA_OPTIONS JDK_JAVAC_OPTIONS
  export JAVA_TOOL_OPTIONS="-XX:-UsePerfData -Djava.io.tmpdir=\"$TMPDIR\" -Duser.home=\"$work/home\""
}

android_sdk_root() {
  local candidate
  for candidate in "${ANDROID_SDK_ROOT:-}" "${ANDROID_HOME:-}" \
      "$HOME/Library/Android/sdk" "$HOME/Android/Sdk"; do
    if [[ -d "$candidate" ]]; then printf '%s\n' "$candidate"; return; fi
  done
  return 1
}

latest_sdk_dir() {
  python3 -B - "$1" "$2" <<'PY'
from pathlib import Path
import re, sys
base, prefix = Path(sys.argv[1]), sys.argv[2]
pattern = re.compile(re.escape(prefix) + r'(\d+(?:\.\d+)*)')
versions = [(tuple(map(int, match[1].split('.'))), p)
            for p in base.iterdir() if p.is_dir() and (match := pattern.fullmatch(p.name))]
if not versions:
    sys.exit(f"No Android SDK releases in {base}")
print(max(versions)[1])
PY
}

package_dex() {
  local output="$1" dexdir="$2"
  [[ -f "$dexdir/classes.dex" ]] || return 1
  (cd "$dexdir" && zip -q "$output" classes*.dex)
}

publish_signing_key() {
  local candidate="$1" key="$2"
  ln "$candidate" "$key" 2>/dev/null || [[ -f "$key" ]]
}

publish_apk() (
  local source="$1" target="$2" staged
  staged="$(mktemp "$(dirname "$target")/.floatingball-apk.XXXXXX")" || exit 1
  trap 'rm -f "$staged"' EXIT
  cp "$source" "$staged" && mv -f "$staged" "$target"
)
