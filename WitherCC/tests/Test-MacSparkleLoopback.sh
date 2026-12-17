#!/bin/bash
set -euo pipefail
umask 077
# Usage: QT_MACOS=/path/to/qt/macos SPARKLE_ZIP=/path/to/pinned.zip bash tests/Test-MacSparkleLoopback.sh arm64|x86_64 positive|unsigned|tampered
[[ $(uname -s) == Darwin && $# == 2 ]] || { echo "macOS and two arguments required"; exit 2; }
cpu=$1; negative=$2
case "$cpu" in arm64) suffix=arm64;; x86_64) suffix=x64;; *) exit 2;; esac
case "$negative" in positive|unsigned|tampered|tampered-feed) ;; *) exit 2;; esac
qt=${QT_MACOS:?Specify Qt macOS SDK}; archive=${SPARKLE_ZIP:?Specify pinned official Sparkle 2.10.1 binary ZIP}
root=$(cd "$(dirname "$0")/.." && pwd -P)
printf '%s  %s\n' 4c2e48a3e50ebcc2c88a58a4c7264a1a99c3c31857ce754357afb9cdb323022a "$archive" | shasum -a 256 -c -
lab=$(mktemp -d /private/tmp/wither-updater-e2e.XXXXXXXX)
echo "$lab"
srv=
cleanup() {
  local rc=$?
  trap - EXIT
  [[ -z "$srv" ]] || kill "$srv" 2>/dev/null || true
  find "$lab/old" "$lab/new" -depth -type d -name '*.app' -exec /bin/rm -rf -- {} \;
  /bin/rm -rf -- "$lab/sparkle"
  /bin/rm -f "$lab/key.pem" "$lab/private.base64" "$lab/http/"*.zip
  exit "$rc"
}
trap cleanup EXIT
mkdir "$lab/http" "$lab/old" "$lab/new" "$lab/home" "$lab/profile"
printf %s "wither-retain-fixture" > "$lab/profile/retained.dat"
ditto -x -k "$archive" "$lab/sparkle"
sparkle="$lab/sparkle/Sparkle.xcframework/macos-arm64_x86_64/Sparkle.framework"
# Only the temporary directory holds the disposable Ed25519 seed, never Keychain.

cat > "$lab/key.swift" <<'EOF'
import Foundation
import CryptoKit
let key=Curve25519.Signing.PrivateKey()
try key.rawRepresentation.base64EncodedString().write(toFile:CommandLine.arguments[1],atomically:true,encoding:.utf8)
print(key.publicKey.rawRepresentation.base64EncodedString())
EOF
pub=$(/usr/bin/swift "$lab/key.swift" "$lab/private.base64")
test "${#pub}" -eq 44
bundle=top.witherlauncher.macupdater.fixture.$(
  openssl rand -hex 5
)
cp "$root/src/"{maclauncherupdate.mm,maclauncherupdate.h,macupdatepolicy.h} "$lab/"
export WITHER_FIXTURE_ARCH="$suffix"
export WITHER_FIXTURE_PATH="$lab"
python3 -u - <<'PY' > "$lab/http.log" 2>&1 &
from http.server import ThreadingHTTPServer,SimpleHTTPRequestHandler
import os
path=os.environ["WITHER_FIXTURE_PATH"]
os.chdir(path+"/http")
s=ThreadingHTTPServer(("127.0.0.1",0),SimpleHTTPRequestHandler)
with open(path+"/port","w") as f: f.write(str(s.server_address[1]))
s.serve_forever()
PY
srv=$!
for i in {1..25}; do [[ -s "$lab/port" ]] && break; sleep .1; done
port=$(cat "$lab/port")
prefix="http://127.0.0.1:$port/"
export WITHER_FIXTURE_URL="$prefix" WITHER_FIXTURE_BUNDLE="$bundle" WITHER_FIXTURE_PUB="$pub"
# Deliberately separate unit: this localhost-only app differs from production only in
# URL/bundle allowlisting and diagnostics, never via a shipping compile flag.
python3 - <<'PY'
import os,pathlib
p=pathlib.Path(os.environ["WITHER_FIXTURE_PATH"])
prefix=os.environ["WITHER_FIXTURE_URL"]; bundle=os.environ["WITHER_FIXTURE_BUNDLE"]
s=p/"macupdatepolicy.h"; b=s.read_text()
b=b.replace('QStringLiteral("https://witherlauncher.top/updates/macos/")+arch+u\'/\'', 'QStringLiteral("'+prefix+'")')
assert prefix in b
s.write_text(b)
s=p/"maclauncherupdate.mm"; b=s.read_text()
b=b.replace('top.witherlauncher.wither',''+bundle)
b=b.replace('self.signedFeed=appcast.signingValidationStatus==', 'std::fprintf(stderr,"feed signature status=%d\\\n",int(appcast.signingValidationStatus)); self.signedFeed=appcast.signingValidationStatus==')
b=b.replace('if(self.finish) self.finish(error);','if(error) std::fprintf(stderr,"Sparkle rejected: %s\\\n",error.localizedDescription.UTF8String); if(self.finish) self.finish(error);')
s.write_text('#include <cstdio>\n'+b)
(p/'macupdateconfig.h').write_text('#pragma once\n#define WITHER_MAC_FEED "'+prefix+'appcast.xml"\n#define WITHER_MAC_ARCH "'+os.environ["WITHER_FIXTURE_ARCH"]+'"\n#define WITHER_MAC_PUBKEY "'+os.environ["WITHER_FIXTURE_PUB"]+'"\n')
PY
cat > "$lab/main.mm" <<'EOF'
#import <AppKit/AppKit.h>
#if defined(__arm64__)
#include <arm_acle.h>
#endif
#include <QGuiApplication>
#include <QTimer>
#include <QFile>
#include "maclauncherupdate.h"
int main(int argc,char **argv){
  QGuiApplication app(argc,argv);
  NSString *version=[NSBundle.mainBundle objectForInfoDictionaryKey:@"CFBundleVersion"];
  QFile log(WITHER_FIXTURE_LOG);
  if(!log.open(QIODevice::WriteOnly|QIODevice::Append)) return 4;
  auto write=[&](QByteArray data){log.write(data+"\n");log.flush();};
  QFile retained(WITHER_FIXTURE_DATA);
  if(!retained.open(QIODevice::ReadOnly) || retained.readAll()!="wither-retain-fixture") return 11;
  write(QByteArray("PROFILE ")+version.UTF8String);
  write(QByteArray("START ")+version.UTF8String);
  if ([version isEqualToString:@"0.40.3"]) return 0;
  bool blocked=true,sent=false;
  MacLauncherUpdate bridge([&]{return !blocked;});
  if(!bridge.configured()){write("CONFIG FAILED");return 3;}
  QObject::connect(&bridge,&MacLauncherUpdate::changed,[&]{
    write(QByteArray("STATE ")+QByteArray::number(bridge.state()));
    if(!bridge.hasVerifiedOffer() || bridge.availableVersion()!="0.40.3" || sent) return;
    sent=true;
    QTimer::singleShot(400,&app,[&] {
      const auto revision=bridge.offerRevision();
      if(bridge.beginOnlineUpdate(revision)) {write("BLOCK FAILED");app.exit(9);return;}
      write("RESTART GATE BLOCKED");
      blocked=false;
      write(bridge.beginOnlineUpdate(revision) ? "ARROW ENTRY ACCEPTED" : "ARROW ENTRY REJECTED");
    });
  });
  QTimer::singleShot(400,&app,[&]{bridge.check();});
  QTimer::singleShot(7500,&app,[&]{write("TIMEOUT");app.exit(10);});
  return app.exec();
}
EOF
# Generate a native fixture app, never launch the user's Wither bundle.
"$qt/libexec/moc" "$lab/maclauncherupdate.h" -o "$lab/moc.cpp"
native_headers=()
[[ "$cpu" != arm64 ]] || native_headers=(-include arm_acle.h)
/usr/bin/clang++ ${native_headers[@]+"${native_headers[@]}"} -std=c++20 -fobjc-arc -fblocks -arch "$cpu" -mmacosx-version-min=13.0 -F"$(dirname "$sparkle")" -F"$qt/lib" -I"$qt/lib/QtCore.framework/Headers" -I"$qt/lib/QtGui.framework/Headers" "-DWITHER_FIXTURE_DATA=\"$lab/profile/retained.dat\"" "-DWITHER_FIXTURE_LOG=\"$lab/result.log\"" "$lab/"{maclauncherupdate.mm,moc.cpp,main.mm} -framework Sparkle -framework QtCore -framework QtGui -framework AppKit -Wl,-rpath,"$qt/lib" -Wl,-rpath,@executable_path/../Frameworks -o "$lab/Fixture"
for which in old new; do
  app="$lab/$which/WitherUpdaterFixture.app"
  mkdir -p "$app/Contents/"{MacOS,Frameworks}
  /usr/bin/ditto "$sparkle" "$app/Contents/Frameworks/Sparkle.framework"
  cp "$lab/Fixture" "$app/Contents/MacOS/WitherUpdaterFixture"
  export WITHER_FIXTURE_INFO="$app/Contents/Info.plist"
  if [[ $which == old ]]; then export WITHER_VERSION=0.40.2; else export WITHER_VERSION=0.40.3; fi
  python3 - <<'PY'
import os,plistlib as p
e=os.environ
p.dump(dict(CFBundleExecutable="WitherUpdaterFixture",CFBundleIdentifier=e["WITHER_FIXTURE_BUNDLE"],CFBundleName="Wither Updater Fixture",CFBundleVersion=e["WITHER_VERSION"],CFBundleShortVersionString=e["WITHER_VERSION"],CFBundlePackageType="APPL",LSMinimumSystemVersion="13.0",SUFeedURL=e["WITHER_FIXTURE_URL"]+"appcast.xml",SUPublicEDKey=e["WITHER_FIXTURE_PUB"],SURequireSignedFeed=True,SUVerifyUpdateBeforeExtraction=True,SUEnableAutomaticChecks=False,SUAllowsAutomaticUpdates=False,NSAppTransportSecurity={"NSAllowsLocalNetworking":True}),open(e["WITHER_FIXTURE_INFO"],"wb"))
PY
  codesign --force --deep --sign - "$app"
done
asset="$lab/http/Wither-macos-${suffix}-0.40.3.zip"
/usr/bin/ditto -c -k --keepParent "$lab/new/WitherUpdaterFixture.app" "$asset"
sg="$lab/sparkle/bin/sign_update"
sig=$("$sg" -p --ed-key-file "$lab/private.base64" "$asset")
size=$(stat -f %z "$asset")
/bin/cat > "$lab/http/appcast.xml" <<EOF
<?xml version="1.0" standalone="yes"?>
<rss xmlns:sparkle="http://www.andymatuschak.org/xml-namespaces/sparkle" version="2.0"><channel>
<title>Wither isolated updater fixture</title><sparkle:bundleIdentifier>$bundle</sparkle:bundleIdentifier>
<item><title>0.40.3</title><sparkle:version>0.40.3</sparkle:version><sparkle:shortVersionString>0.40.3</sparkle:shortVersionString><sparkle:minimumSystemVersion>13.0</sparkle:minimumSystemVersion>
<enclosure url="${prefix}Wither-macos-${suffix}-0.40.3.zip" sparkle:edSignature="$sig" length="$size" type="application/octet-stream" /></item></channel></rss>
EOF
if [[ "$negative" != unsigned ]]; then
  "$sg" --ed-key-file "$lab/private.base64" "$lab/http/appcast.xml"
  "$sg" --verify --ed-key-file "$lab/private.base64" "$lab/http/appcast.xml"
fi
"$sg" --verify --ed-key-file "$lab/private.base64" "$asset" "$sig"
if [[ "$negative" == tampered-feed ]]; then
  python3 - "$lab/http/appcast.xml" <<'MUTATE'
from pathlib import Path
import sys
p=Path(sys.argv[1]); body=p.read_bytes()
a=b"Wither isolated updater fixture"; b=b"Wither corrupted update fixture"
assert len(a)==len(b) and body.count(a)==1
p.write_bytes(body.replace(a,b))
MUTATE
fi
if [[ "$negative" == tampered ]]; then
  printf 'X' | dd of="$asset" bs=1 seek=100 conv=notrunc 2>/dev/null
fi
rm "$lab/private.base64"
HOME="$lab/home" CFFIXED_USER_HOME="$lab/home" QT_QPA_PLATFORM=cocoa /usr/bin/arch -"$cpu" "$lab/old/WitherUpdaterFixture.app/Contents/MacOS/WitherUpdaterFixture" >"$lab/native.log" 2>&1 &
app_pid=$!
for i in {1..9}; do if grep -q '^START 0.40.3' "$lab/result.log" 2>/dev/null || ! kill -0 "$app_pid" 2>/dev/null; then break; fi; sleep 1; done
for i in {1..1}; do if grep -q '^START 0.40.3' "$lab/result.log" 2>/dev/null; then break; fi; sleep 1; done
if kill -0 "$app_pid" 2>/dev/null; then kill "$app_pid" || true; fi
cat "$lab/result.log" "$lab/http.log" "$lab/native.log"
plutil -extract CFBundleVersion raw -o - "$lab/old/WitherUpdaterFixture.app/Contents/Info.plist"
current=$(plutil -extract CFBundleVersion raw -o - "$lab/old/WitherUpdaterFixture.app/Contents/Info.plist")
case "$negative" in
  positive)
    test "$current" = 0.40.3
    grep -q '^RESTART GATE BLOCKED' "$lab/result.log"
    grep -q '^ARROW ENTRY ACCEPTED' "$lab/result.log"
    grep -q '^PROFILE 0.40.3' "$lab/result.log"
    grep -q '^START 0.40.3' "$lab/result.log"
    ;;
  unsigned|tampered-feed)
    test "$current" = 0.40.2
    if grep -Eq '^START 0.40.3|^ARROW ENTRY ACCEPTED' "$lab/result.log" || grep -q 'GET /Wither-macos-' "$lab/http.log"; then
      echo "Unsigned feed accepted" >&2; exit 1
    fi
    grep -q 'update feed is improperly signed' "$lab/native.log"
    ;;
  tampered)
    test "$current" = 0.40.2
    if grep -q '^START 0.40.3' "$lab/result.log"; then echo "Tampered ZIP accepted" >&2; exit 1; fi
    grep -q 'GET /Wither-macos-' "$lab/http.log"
    grep -q 'update is improperly signed' "$lab/native.log"
    ;;
esac
test "$(cat "$lab/profile/retained.dat")" = "wither-retain-fixture"
grep -q '^PROFILE 0.40.2' "$lab/result.log"
echo "PASS $cpu $negative"
