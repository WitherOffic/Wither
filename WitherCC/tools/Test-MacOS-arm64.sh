#!/bin/bash
# Non-destructive preflight. Does not build Wither, mount an image, or create a DMG.
set -euo pipefail
export LC_ALL=C
repo="$(cd "$(dirname "$0")/.." && pwd -P)"
printf 'Host: %s %s\n' "$(uname -s)" "$(uname -m)"
if [[ "$(uname -s)" != Darwin ]]; then
  printf 'macOS is required for native installer checks.\n' >&2
  exit 2
fi
printf 'macOS: %s\n' "$(/usr/bin/sw_vers -productVersion)"
if [[ "$(uname -m)" != arm64 ]]; then
  printf 'Expected a native Apple Silicon shell (not an Intel/Rosetta shell).\n' >&2
  exit 2
fi
/bin/bash -n "$repo/tools/Package-MacOS-arm64.sh"
printf 'Packaging Bash syntax: OK\n'
missing=0
for tool in hdiutil sips iconutil tiffutil osascript codesign; do
  if [[ -x "/usr/bin/$tool" ]]; then printf '%s: OK\n' "$tool"
  else printf '%s: missing\n' "$tool"; missing=1
  fi
done
if dev=$(/usr/bin/xcode-select -p 2>/dev/null) && [[ -d "$dev" ]]; then
  printf 'Developer tools: configured\n'
  if /usr/bin/xcrun --find clang >/dev/null 2>&1; then printf 'Compiler: OK\n'
  else printf 'Compiler: missing\n'; missing=1
  fi
else
  printf 'Developer tools: not configured\n'; missing=1
fi
for tool in cmake ninja qtpaths macdeployqt; do
  if command -v "$tool" >/dev/null 2>&1; then printf '%s: on PATH\n' "$tool"
  else printf '%s: not on PATH (may be installed separately)\n' "$tool"
  fi
done
for asset in installer-macos-background.png WitherBrand.png; do
  p="$repo/assets/$asset"
  if [[ ! -s "$p" ]]; then printf '%s: missing\n' "$asset"; missing=1; continue; fi
  printf '%s:\n' "$asset"
  /usr/bin/sips -g format -g pixelWidth -g pixelHeight "$p"
done
printf 'No app or DMG was built.\n'
exit "$missing"
