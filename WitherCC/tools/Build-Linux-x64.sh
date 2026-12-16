#!/usr/bin/env bash
# Run in a disposable, offline Linux x86_64 environment with Qt 6.8+ installed.
set -euo pipefail
umask 077
export LC_ALL=C
expected=3ce87e30552649df4b592e054e9a7068e49d06fc07df35cfb95abc876e6201ee
status_build=90f99dfb1e4a7370859797f136f4ad0a4771d910ed6aa9fa5f5879cbe5a22edd
verify=false
if [[ ${1:-} == --verify-only ]]; then verify=true; shift; fi
if [[ $# != 1 ]]; then echo "Usage: bash Build-Linux-x64.sh [--verify-only] ARCHIVE | --tree" >&2; exit 2; fi
if [[ $1 != --tree ]]; then
    archive=$(realpath "$1")
    actual=$(sha256sum -- "$archive" | cut -d ' ' -f1)
    [[ $actual == "$expected" || $actual == "$status_build" ]] || { echo "Source archive SHA-256 mismatch" >&2; exit 1; }
    entries=$(tar -tzf "$archive")
    for item in CMakeLists.txt Main.qml src/main.cpp tests/fixtures/instances.json; do
        grep -Fxq "$item" <<< "$entries" || { echo "Missing $item" >&2; exit 1; }
    done
    printf 'Verified %s\n' "$actual"
    if $verify; then exit 0; fi
elif $verify; then exit 2; fi
[[ $(uname -sm) == 'Linux x86_64' ]] || { echo "Native Linux x86_64 required" >&2; exit 2; }
for tool in cmake ctest ninja c++ readelf timeout; do command -v "$tool" >/dev/null; done
jobs=${JOBS:-4}
[[ $jobs =~ ^[1-9][0-9]?$ ]] || exit 2
out=$(mktemp -d "$PWD/wither-linux-XXXXXXXX")
echo "Build and test results: $out"
if [[ $1 == --tree ]]; then
    src=$(cd "$(dirname "$0")/.." && pwd -P)
else
    src="$out/src"
    mkdir "$src"
    tar -xzf "$archive" -C "$src" --no-same-owner --no-same-permissions
fi
build="$out/build"
export HOME="$out/home" TMPDIR="$out/tmp" XDG_RUNTIME_DIR="$out/run"
export XDG_DATA_HOME="$HOME/data" XDG_CACHE_HOME="$HOME/cache" XDG_CONFIG_HOME="$HOME/config" XDG_STATE_HOME="$HOME/state"
mkdir -p "$HOME" "$TMPDIR" "$XDG_RUNTIME_DIR" "$XDG_DATA_HOME" "$XDG_CACHE_HOME" "$XDG_CONFIG_HOME" "$XDG_STATE_HOME"
unset DISPLAY WAYLAND_DISPLAY DBUS_SESSION_BUS_ADDRESS QT_PLUGIN_PATH QML_IMPORT_PATH QML2_IMPORT_PATH
export QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software
export LC_ALL=C.UTF-8
{ uname -sm; cmake --version; c++ --version; ninja --version; } > "$out/tools.log"
cmake -S "$src" -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON \
    -DCMAKE_CXX_COMPILER="$(command -v c++)" 2>&1 | tee "$out/configure.log"
cmake --build "$build" --parallel "$jobs" --target Wither library-tests server-runtime-tests \
    account-progress-tests friends-roster-tests chat-page-tests fabric-profile-tests vanilla-launch-plan-tests \
    2>&1 | tee "$out/build.log"
readelf -h "$build/Wither" > "$out/elf.txt"
grep -q 'ELF64' "$out/elf.txt" && grep -q 'X86-64' "$out/elf.txt" || exit 1
sha256sum "$build/Wither" > "$out/sha256.txt"
timeout 45s "$build/Wither" --smoke --library "$src/tests/fixtures/instances.json" > "$out/smoke.log" 2>&1
tests='^(library-model|mrpack-library-import|server-runtime|account-progress|friends-roster|chat-page|fabric-profile|vanilla-launch-plan|preview-storage-isolation|qml-server-profiles|qml-server-world)$'
count=11
if [[ -f $src/tests/localstatuschecks.h ]]; then
    tests="$tests|^server-local-status$"
    count=12
fi
ctest --test-dir "$build" -N -R "$tests" > "$out/selected.txt"
grep -q "Total Tests: $count$" "$out/selected.txt" || exit 1
ctest --test-dir "$build" -R "$tests" --no-tests=error --output-on-failure --timeout 90 \
    -j 1 2>&1 | tee "$out/ctest.log"
if grep -Eq 'Skipped|Not Run' "$out/ctest.log"; then exit 1; fi
echo "Verified ELF x86_64, Wither --smoke and $count CTest cases in $out"
