#!/usr/bin/env bash
# Build the exact 0.40.0 working tree on a native macOS host. No upload or Developer ID signing.
set -euo pipefail
umask 022
usage() { printf '%s\n' 'Usage: bash tools/Build-MacOS-0.40.0.sh arm64|x86_64 /path/to/Qt/macos /existing/output [--finder-dmg]'; }
if [[ ${1:-} == --help ]]; then usage; exit 0; fi
if [[ $# != 3 && ( $# != 4 || ${4:-} != --finder-dmg ) ]]; then usage >&2; exit 2; fi
arch=$1
case "$arch" in arm64) suffix=arm64;; x86_64) suffix=x64;; *) usage >&2; exit 2;; esac
[[ "$(uname -sm)" == "Darwin $arch" ]] || { echo "Native macOS $arch is required" >&2; exit 2; }
src=$(cd "$(dirname "$0")/.." && pwd -P)
qt=$(cd "$2" && pwd -P)
output=$(cd "$3" && pwd -P)
[[ -x "$qt/bin/macdeployqt" ]] || { echo "Qt 6.8+ macOS SDK and macdeployqt required" >&2; exit 2; }
[[ ! -e "$output/Wither-macos-$suffix.zip" && ! -L "$output/Wither-macos-$suffix.zip" ]] || { echo "ZIP already exists" >&2; exit 2; }
work=$(mktemp -d "$output/wither-0.40.0-macos-$suffix.XXXXXXXX")
printf 'Working files and logs: %s\n' "$work"
cmake -S "$src" -B "$work/build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_PREFIX_PATH="$qt" -DCMAKE_OSX_ARCHITECTURES="$arch" \
  -DWITHER_CC_RELEASE_VERSION=0.40.0 2>&1 | tee "$work/configure.log"
cmake --build "$work/build" --parallel "${JOBS:-4}" --target Wither 2>&1 | tee "$work/build.log"
app="$work/build/Wither.app"
binary="$app/Contents/MacOS/Wither"
[[ "$(/usr/bin/lipo -archs "$binary")" == "$arch" ]] || { echo "Wrong executable architecture" >&2; exit 1; }
unset QT_PLUGIN_PATH QML_IMPORT_PATH QML2_IMPORT_PATH
"$qt/bin/macdeployqt" "$app" -qmldir="$src" -no-codesign 2>&1 | tee "$work/macdeployqt.log"
APP=$(
  WITHER_MACOS_ARCH="$arch" /bin/bash "$src/tools/Package-MacOS-arm64.sh" --prepare-app "$app" "$work"
)
plist="$APP/Contents/Info.plist"
for key in CFBundleVersion CFBundleShortVersionString; do
  if /usr/bin/plutil -extract "$key" raw -o - "$plist" >/dev/null 2>&1; then
    /usr/bin/plutil -replace "$key" -string 0.40.0 "$plist"
  else
    /usr/bin/plutil -insert "$key" -string 0.40.0 "$plist"
  fi
done
# Local ad-hoc signing only (in particular Apple Silicon requires signed executable pages).
# The bundle contains only this build and dependencies staged by the chosen Qt SDK.
/usr/bin/codesign --force --deep --sign - "$APP"
/usr/bin/codesign --verify --deep --strict "$APP"
mkdir "$work/home" "$work/data"
HOME="$work/home" CFFIXED_USER_HOME="$work/home" QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software \
  "$APP/Contents/MacOS/Wither" --version | tee "$work/version.log"
grep -Eq '^Wither 0[.]40[.]0([[:space:]]*)$' "$work/version.log"
HOME="$work/home" CFFIXED_USER_HOME="$work/home" QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software \
  "$APP/Contents/MacOS/Wither" --smoke --portable-data "$work/data" --library "$src/tests/fixtures/instances.json" \
  2>&1 | tee "$work/smoke.log"
candidate="$work/Wither-macos-$suffix.zip"
/usr/bin/ditto -c -k --keepParent "$APP" "$candidate"
mkdir "$work/zip-check"
/usr/bin/ditto -x -k "$candidate" "$work/zip-check"
/usr/bin/codesign --verify --deep --strict "$work/zip-check/Wither.app"
cmp "$APP/Contents/MacOS/Wither" "$work/zip-check/Wither.app/Contents/MacOS/Wither"
if [[ ${4:-} == --finder-dmg ]]; then
  WITHER_MACOS_ARCH="$arch" /bin/bash "$src/tools/Package-MacOS-arm64.sh" "$APP" "$output"
fi
ln "$candidate" "$output/"
/usr/bin/shasum -a 256 "$output/Wither-macos-$suffix.zip"
