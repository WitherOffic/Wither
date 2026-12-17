#!/usr/bin/env bash
# Build Wither on native macOS. No uploading or Developer ID signing.
set -euo pipefail
umask 022
usage() { printf '%s\n' 'Usage: WITHER_OPENSSL_ROOT=/absolute/approved/static-openssl-3 bash tools/Build-MacOS-0.40.0.sh arm64|x86_64 /path/to/Qt/macos /existing/output [--finder-dmg|--prepare-for-signing]'; }
if [[ ${1:-} == --help ]]; then usage; exit 0; fi
if [[ $# != 3 && ( $# != 4 || ( ${4:-} != --finder-dmg && ${4:-} != --prepare-for-signing ) ) ]]; then
  usage >&2; exit 2
fi
# The macOS launcher opens the matching release page; it never installs from the app.
case "${WITHER_REQUIRE_MAC_UPDATER:-OFF}" in
  0|OFF|FALSE|NO|off|false|no) ;;
  *) echo "Native macOS updater retired; Wither opens GitHub releases instead." >&2; exit 2 ;;
esac
if [[ -n ${WITHER_MAC_UPDATE_FEED:-} || -n ${WITHER_MAC_UPDATE_ED25519:-} || -n ${WITHER_SPARKLE_ARCHIVE:-} ]]; then
  echo "Remove obsolete native macOS updater inputs." >&2; exit 2
fi
arch=$1
release_version=${WITHER_RELEASE_VERSION:-0.40.0}
[[ "$release_version" =~ ^(0|[1-9][0-9]{0,3})[.](0|[1-9][0-9]{0,3})[.](0|[1-9][0-9]{0,3})$ ]] || { echo "Invalid WITHER_RELEASE_VERSION" >&2; exit 2; }
case "$arch" in arm64) suffix=arm64;; x86_64) suffix=x64;; *) usage >&2; exit 2;; esac
[[ "$(uname -sm)" == "Darwin $arch" ]] || { echo "Native macOS $arch is required" >&2; exit 2; }
src=$(cd "$(dirname "$0")/.." && pwd -P)
qt=$(cd "$2" && pwd -P)
output=$(cd "$3" && pwd -P)
[[ -x "$qt/bin/macdeployqt" ]] || { echo "Qt 6.8+ macOS SDK and macdeployqt required" >&2; exit 2; }
[[ ! -e "$output/Wither-macos-$suffix.zip" && ! -L "$output/Wither-macos-$suffix.zip" ]] || { echo "ZIP already exists" >&2; exit 2; }
[[ ${WITHER_OPENSSL_ROOT:-} == /* && -d "$WITHER_OPENSSL_ROOT" ]] || {
  echo "Set WITHER_OPENSSL_ROOT to the verified static OpenSSL 3 SDK for $arch." >&2; exit 2;
}
crypto_root=$(cd "$WITHER_OPENSSL_ROOT" && pwd -P)
crypto_archive="$crypto_root/lib/libcrypto.a"
[[ -f "$crypto_archive" && ! -L "$crypto_archive" && -r "$crypto_root/include/openssl/evp.h" ]] || {
  echo "OpenSSL SDK needs lib/libcrypto.a and include/openssl/evp.h." >&2; exit 2;
}
/usr/bin/lipo -verify_arch "$arch" "$crypto_archive" || exit 2
work=$(mktemp -d "$output/wither-$release_version-macos-$suffix.XXXXXXXX")
printf 'Working files and logs: %s\n' "$work"
cmake -S "$src" -B "$work/build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_PREFIX_PATH="$qt" -DCMAKE_OSX_ARCHITECTURES="$arch" -DCMAKE_OSX_DEPLOYMENT_TARGET=13.0 \
  -DOPENSSL_ROOT_DIR="$crypto_root" -DOPENSSL_USE_STATIC_LIBS=TRUE \
  -DOPENSSL_INCLUDE_DIR="$crypto_root/include" -DOPENSSL_CRYPTO_LIBRARY="$crypto_archive" \
  -DBUILD_TESTING=ON -DWITHER_CC_RELEASE_VERSION="$release_version" 2>&1 | tee "$work/configure.log"
cmake --build "$work/build" --parallel "${JOBS:-4}" --target Wither launcher-update-tests github-release-link-tests 2>&1 | tee "$work/build.log"
ctest --test-dir "$work/build" -R '^(launcher-signed-update|github-release-link-policy)$' --no-tests=error --output-on-failure \
  2>&1 | tee "$work/update-trust.log"
app="$work/build/Wither.app"
binary="$app/Contents/MacOS/Wither"
[[ "$(/usr/bin/lipo -archs "$binary")" == "$arch" ]] || { echo "Wrong executable architecture" >&2; exit 1; }
unset QT_PLUGIN_PATH QML_IMPORT_PATH QML2_IMPORT_PATH
"$qt/bin/macdeployqt" "$app" -qmldir="$src" 2>&1 | tee "$work/macdeployqt.log"
APP=$(
  WITHER_MACOS_ARCH="$arch" /bin/bash "$src/tools/Package-MacOS-arm64.sh" --prepare-app "$app" "$work"
)
plist="$APP/Contents/Info.plist"
for key in CFBundleVersion CFBundleShortVersionString; do
  if /usr/bin/plutil -extract "$key" raw -o - "$plist" >/dev/null 2>&1; then
    /usr/bin/plutil -replace "$key" -string "$release_version" "$plist"
  else
    /usr/bin/plutil -insert "$key" -string "$release_version" "$plist"
  fi
done
if [[ ${4:-} == --prepare-for-signing ]]; then
  printf 'Prepared bundle, NOT for distribution: %s\n' "$APP"
  printf '%s\n' 'Developer ID signing, notarization, verification, and release packaging are separate steps.'
  exit 0
fi
# Do not replace an existing Developer ID signature even in a local build.
signature=$(/usr/bin/codesign -dv --verbose=4 "$APP" 2>&1 || :)
if /usr/bin/grep -q '^Authority=Developer ID Application:' <<< "$signature"; then
  echo "Refusing to overwrite an existing Developer ID signature." >&2; exit 1
fi
# Local ad-hoc signing only (in particular Apple Silicon requires signed executable pages).
# The bundle contains only this build and dependencies staged by the chosen Qt SDK.
/usr/bin/codesign --force --deep --sign - "$APP"
/usr/bin/codesign --verify --deep --strict "$APP"
mkdir "$work/home" "$work/data"
HOME="$work/home" CFFIXED_USER_HOME="$work/home" QT_QPA_PLATFORM=cocoa QT_QUICK_BACKEND=software \
  "$APP/Contents/MacOS/Wither" --version | tee "$work/version.log"
[[ "$(tr -d '\r\n' < "$work/version.log")" == "Wither $release_version" ]]
HOME="$work/home" CFFIXED_USER_HOME="$work/home" QT_QPA_PLATFORM=cocoa QT_QUICK_BACKEND=software \
  "$APP/Contents/MacOS/Wither" --smoke --portable-data "$work/data" --library "$src/tests/fixtures/instances.json" \
  2>&1 | tee "$work/smoke.log"
# Synthetic loopback fixtures, no real account, messages or transfer.
mkdir "$work/relay-home"
for fixture in relay-fixture.json relay-outgoing-fixture.json; do
  HOME="$work/relay-home" CFFIXED_USER_HOME="$work/relay-home" QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software \
    "$APP/Contents/MacOS/Wither" --wither-relay-ui-fixture "$src/tests/$fixture" \
    2>&1 | tee "$work/$fixture.log"
done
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
