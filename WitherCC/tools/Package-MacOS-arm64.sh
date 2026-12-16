#!/usr/bin/env bash
# Build the actual Wither Finder window, not a GUI screenshot.
set -euo pipefail
umask 022
usage() {
    cat <<'HELP'
Usage: bash tools/Package-MacOS-arm64.sh [--require-signed] /path/to/Wither.app /existing/output
       bash tools/Package-MacOS-arm64.sh --prepare-app /path/to/Wither.app /existing/output
Builds Wither-macos-arm64.dmg from a deployed, branded Wither.app without overwriting an existing file.
--prepare-app makes a fresh branded copy before signing; this does not build the DMG.
--require-signed verifies an existing Developer ID signature; this script never signs or publishes.
HELP
}
fail() { printf 'Wither DMG: %s\n' "$*" >&2; exit 1; }
mode=dmg
require_signed=false
case "${1:-}" in
    --help|-h) usage; exit 0 ;;
    --prepare-app) mode=prepare; shift ;;
    --require-signed) require_signed=true; shift ;;
esac
[[ $# == 2 ]] || { usage >&2; exit 2; }
# Never approximate Finder layout or a Mach-O package on another operating system.
mac_arch=${WITHER_MACOS_ARCH:-arm64}
case "$mac_arch" in arm64) artifact_arch=arm64;; x86_64) artifact_arch=x64;; *) fail "Unknown macOS architecture.";; esac
[[ "$(/usr/bin/uname -sm)" == "Darwin $mac_arch" ]] || fail "A native macOS $mac_arch shell is required."
repo=$(cd -- "$(dirname -- "$0")/.." && pwd -P)
src=$(cd -- "$1" && pwd -P)
out=$(cd -- "$2" && pwd -P)
[[ "${src##*/}" == "Wither.app" ]] || fail "Input must be a Wither.app bundle."
[[ "$out/" != "$src/"* ]] || fail "Write outside the input application."
plist="$src/Contents/Info.plist"
binary="$src/Contents/MacOS/Wither"
for path in "$src/Contents" "$src/Contents/MacOS" "$src/Contents/Resources" "$src/Contents/Resources/Wither.icns"; do
    [[ ! -L "$path" ]] || fail "An application path is a symbolic link: $path"
done
[[ -f "$plist" && ! -L "$plist" && -x "$binary" && ! -L "$binary" ]] || fail "Missing application executable or Info.plist."
[[ "$(/usr/bin/plutil -extract CFBundleExecutable raw -o - "$plist")" == Wither ]] || fail "Unexpected CFBundleExecutable."
/usr/bin/lipo -verify_arch "$mac_arch" "$binary" || fail "Application has no $mac_arch slice."
# Existing release ZIP remains a separate artifact.
[[ -d "$src/Contents/Frameworks/QtCore.framework" ]] || fail "Deploy Qt with macdeployqt before packaging."
stock_icon="$repo/assets/WitherBrand.png"
mock_art="$repo/assets/installer-macos-background.png"
[[ -s "$stock_icon" && -s "$mock_art" ]] || fail "Wither icon or approved background is missing."

if [[ "$mode" == prepare ]]; then
    # The bundle's resource seal must be applied after adding the icon.
    info=$(/usr/bin/codesign -dv --verbose=4 "$src" 2>&1 || :)
    if /usr/bin/grep -q '^Authority=Developer ID Application:' <<< "$info"; then
        fail "Prepare the icon before applying your Developer ID signature."
    fi
    scratch=$(/usr/bin/mktemp -d "$out/wither-macos-stage.XXXXXXXX")
    copy="$scratch/Wither.app"
    icons="$scratch/Wither.iconset"
    /usr/bin/ditto "$src" "$copy"
    /bin/mkdir -p "$icons" "$copy/Contents/Resources"
    for size in 16 32 128 256 512; do
        /usr/bin/sips -z "$size" "$size" "$stock_icon" --out "$icons/icon_${size}x${size}.png" >/dev/null
        pixels=$((size*2))
        /usr/bin/sips -z "$pixels" "$pixels" "$stock_icon" --out "$icons/icon_${size}x${size}@2x.png" >/dev/null
    done
    /usr/bin/iconutil -c icns -o "$copy/Contents/Resources/Wither.icns" "$icons"
    copy_plist="$copy/Contents/Info.plist"
    if /usr/bin/plutil -extract CFBundleIconFile raw -o - "$copy_plist" >/dev/null 2>&1; then
        /usr/bin/plutil -replace CFBundleIconFile -string Wither.icns "$copy_plist"
    else
        /usr/bin/plutil -insert CFBundleIconFile -string Wither.icns "$copy_plist"
    fi
    /usr/bin/plutil -lint "$copy_plist" >/dev/null
    printf '%s\n' "$copy"
    exit 0
fi

app_icon=$(/usr/bin/plutil -extract CFBundleIconFile raw -o - "$plist" 2>/dev/null || :)
[[ "$app_icon" == Wither.icns && -f "$src/Contents/Resources/$app_icon" ]] || fail "Use --prepare-app to add the branded app icon before signing."
if "$require_signed"; then
    /usr/bin/codesign --verify --deep --strict "$src"
    signature=$(/usr/bin/codesign -dv --verbose=4 "$src" 2>&1)
    /usr/bin/grep -q '^Authority=Developer ID Application:' <<< "$signature" || fail "Not signed with Developer ID Application."
fi

result="$out/Wither-macos-$artifact_arch.dmg"
[[ ! -e "$result" && ! -L "$result" ]] || fail "Artifact already exists: $result"
scratch=$(/usr/bin/mktemp -d "$out/.wither-dmg.XXXXXXXX")
stage="$scratch/stage"
mnt="$scratch/mount"
mounted=false
cleanup() {
    local rc=$?
    local scratch_device mount_device
    trap - EXIT INT TERM
    if [[ -d "$mnt" ]]; then
        scratch_device=$(/usr/bin/stat -f %d "$scratch") || exit 1
        mount_device=$(/usr/bin/stat -f %d "$mnt") || exit 1
    fi
    if "$mounted" || [[ -n "${mount_device:-}" && "$mount_device" != "$scratch_device" ]]; then
        if ! /usr/bin/hdiutil detach "$mnt" >/dev/null 2>&1; then
            printf 'Wither DMG: could not detach; left temporary folder intact: %s\n' "$scratch" >&2
            exit 1
        fi
    fi
    case "$scratch" in
        "$out"/.wither-dmg.*) /bin/rm -rf -- "$scratch" ;;
        *) printf 'Wither DMG: refusing to remove unexpected path: %s\n' "$scratch" >&2; exit 1 ;;
    esac
    exit "$rc"
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM
/bin/mkdir -p "$stage/.background" "$mnt"
/usr/bin/ditto "$src" "$stage/Wither.app"
/bin/ln -s /Applications "$stage/Программы"
# 720×420 Finder points, with both standard and Retina representations.
# Finder renders actual app and folder icons independently of the background.
/usr/bin/sips -z 420 720 "$mock_art" --out "$scratch/background.png" >/dev/null
/usr/bin/sips -z 840 1440 "$mock_art" --out "$scratch/background@2x.png" >/dev/null
/usr/bin/tiffutil -cathidpicheck "$scratch/background.png" "$scratch/background@2x.png" -out "$stage/.background/background.tiff" >/dev/null
rw="$scratch/layout.dmg"
built="$scratch/Wither-macos-$artifact_arch.dmg"
/usr/bin/hdiutil create -quiet -fs HFS+ -volname Wither -format UDRW -srcfolder "$stage" "$rw"
/usr/bin/hdiutil attach -quiet -readwrite -noautoopen -owners off -mountpoint "$mnt" "$rw"
mounted=true
# Finder must already be running in a logged-in GUI session. Automation denial
# or a failure to persist the layout is fatal: never ship a blank fallback.
/usr/bin/osascript - "$mnt" "Программы" <<'FINDER'
on run argv
    set volumePath to (item 1 of argv) & "/"
    set folderLabel to item 2 of argv
    set rootAlias to (POSIX file volumePath) as alias
    set artAlias to (POSIX file (volumePath & ".background/background.tiff")) as alias
    tell application "Finder"
        with timeout of 30 seconds
            open rootAlias
            set targetWindow to missing value
            repeat 20 times
                repeat with possibleWindow in Finder windows
                    try
                        if (target of possibleWindow as alias) is rootAlias then
                            set targetWindow to contents of possibleWindow
                            exit repeat
                        end if
                    end try
                end repeat
                if targetWindow is not missing value then exit repeat
                delay 0.15
            end repeat
            if targetWindow is missing value then error "Could not identify the mounted Wither window."
            set current view of targetWindow to icon view
            set toolbar visible of targetWindow to false
            set statusbar visible of targetWindow to false
            set bounds of targetWindow to {145, 130, 865, 580}
            set optionsRef to icon view options of targetWindow
            set arrangement of optionsRef to not arranged
            set icon size of optionsRef to 120
            set text size of optionsRef to 15
            set background picture of optionsRef to artAlias
            set position of item "Wither.app" of targetWindow to {216, 221}
            set position of item folderLabel of targetWindow to {511, 221}
            try
                set extension hidden of (item "Wither.app" of targetWindow) to true
            end try
            delay 1
            close targetWindow
        end timeout
    end tell
end run
FINDER
# Finder writes .DS_Store asynchronously when the view is closed.
for attempt in 1 2 3 4 5; do
    [[ -s "$mnt/.DS_Store" ]] && break
    /bin/sleep 1
done
[[ -s "$mnt/.DS_Store" ]] || fail "Finder did not persist the installer layout."
/bin/cp "$mnt/.DS_Store" "$scratch/layout-proof"
/usr/bin/hdiutil detach -quiet "$mnt"
mounted=false
/usr/bin/hdiutil convert -quiet "$rw" -format UDZO -o "$built"
/usr/bin/hdiutil verify -quiet "$built"
/usr/bin/hdiutil attach -quiet -readonly -noautoopen -nobrowse -owners off -mountpoint "$mnt" "$built"
mounted=true
[[ "$(/usr/bin/readlink "$mnt/Программы")" == /Applications ]] || fail "Applications link is missing."
/usr/bin/cmp -s "$binary" "$mnt/Wither.app/Contents/MacOS/Wither" || fail "Packaged executable differs from input."
/usr/bin/cmp -s "$stage/.background/background.tiff" "$mnt/.background/background.tiff" || fail "Mounted artwork differs from staging."
/usr/bin/cmp -s "$scratch/layout-proof" "$mnt/.DS_Store" || fail "The read-only image lost its Finder layout."
if "$require_signed"; then /usr/bin/codesign --verify --deep --strict "$mnt/Wither.app"; fi
/usr/bin/hdiutil detach -quiet "$mnt"
mounted=false
# Atomic no-overwrite publication to the local output directory only.
/bin/ln "$built" "$out/" || fail "Could not publish local candidate; output may already exist or not support hard links."
/usr/bin/shasum -a 256 "$result"

