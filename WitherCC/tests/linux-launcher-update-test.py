"""Isolated test of signed Linux update transfer, worker, restart and rollback."""
import base64, hashlib, json, os, subprocess, sys, tempfile, time, zipfile
from pathlib import Path
fixture = Path(sys.argv[1]).resolve(strict=True)
openssl = sys.argv[2]
if os.geteuid() == 0:
    raise SystemExit("Portable update intentionally refuses elevation")
marker = "WitherPortableLinux.version"
conf = b"[Paths]\nPrefix=..\nLibraries=lib\nPlugins=plugins\nQmlImports=qml\n"
runtime_paths = (
    "lib/libQt6Core.so.6", "lib/libQt6Gui.so.6", "lib/libQt6Network.so.6",
    "lib/libQt6Qml.so.6", "lib/libQt6Quick.so.6", "lib/libQt6QuickControls2.so.6",
    "plugins/platforms/libqxcb.so",
)
A, D, E = "0.40.3", "0.40.7", "0.40.8"
data = fixture.read_bytes()

def image(version, failure=False):
    return {"bin/Wither": data + version.encode(), "bin/qt.conf": conf,
            marker: f"WitherCC.LinuxPortable.v1\n{version}\n".encode(),
            "qml/QtQuick/qmldir": b"module QtQuick\n",
            "qml/QtQuick/Controls/Basic/qmldir": b"module QtQuick.Controls.Basic\n",
            "demo/library-reference.json": b"forced startup failure" if failure else b"{}",
            **{name: data for name in runtime_paths}}

with tempfile.TemporaryDirectory(prefix="wither-linux-update-test-") as directory:
    home = Path(directory).resolve()
    app, profile = home / "Wither Portable", home / "Player"
    profile.mkdir()
    game = profile / "mods"
    game.mkdir()
    sentinel = game / "do-not-touch"
    sentinel.write_bytes(b"untouched user data")
    key, public = home / "fixture.key", home / "fixture.der"
    subprocess.run([openssl, "ecparam", "-name", "prime256v1", "-genkey", "-noout", "-out", key], check=True)
    subprocess.run([openssl, "pkey", "-in", key, "-pubout", "-outform", "DER", "-out", public], check=True)
    env = dict(os.environ, HOME=str(home), WITHER_FIXTURE_PUBLIC=str(public), TMPDIR=str(home))
    for k in ("XDG_CONFIG_HOME", "XDG_DATA_HOME", "XDG_CACHE_HOME", "QT_PLUGIN_PATH"):
        env.pop(k, None)
    for name, value in image(A).items():
        f = app / name
        f.parent.mkdir(parents=True, exist_ok=True)
        f.write_bytes(value)
    exe = app / "bin/Wither"
    exe.chmod(0o700)

    def signed(version, entries, stem, suffix=""):
        package, envelope = home / f"{stem}.zip", home / f"{stem}.json"
        with zipfile.ZipFile(package, "w", compression=zipfile.ZIP_DEFLATED) as z:
            for n, b in entries.items():
                z.writestr(n, b)
        payload = json.dumps(dict(Product="WitherCC", Channel="stable", Platform="linux-x64",
                                  Package="portable-zip", Version=version,
                                  Url=f"https://witherlauncher.top/updates/linux-x64/Wither-{version}-linux-x64-update.zip{suffix}", Size=package.stat().st_size,
                                  Sha256=hashlib.sha256(package.read_bytes()).hexdigest()),
                             separators=(",", ":")).encode()
        sig = subprocess.run([openssl, "dgst", "-sha256", "-sign", key], input=payload, check=True,
                             stdout=subprocess.PIPE).stdout
        envelope.write_text(json.dumps({"Payload": base64.b64encode(payload).decode(),
                                        "Signature": base64.b64encode(sig).decode()}), encoding="utf-8")
        return envelope, package

    def start(mode, pair):
        subprocess.run([exe, mode, *pair, profile], env=env, check=True, timeout=30)

    def version():
        return subprocess.check_output([exe, "--version"], env=env, timeout=10).decode().strip()

    def wait(check, description):
        until = time.monotonic() + 35
        while time.monotonic() < until:
            if check():
                return
            time.sleep(.1)
        raise AssertionError(description)

    def unchanged(check_version):
        assert version() == "Wither " + check_version
        assert sentinel.read_bytes() == b"untouched user data"

    d = signed(D, image(D), "latest-d")
    e = signed(E, image(E), "latest-e")
    (app / marker).rename(app / "pre-marker")
    start("--must-be-manual", d)
    (app / "pre-marker").rename(app / marker)
    (app / "saves").mkdir()
    start("--must-be-manual", d)
    (app / "saves").rmdir()
    unsafe = signed(D, {**image(D), "mods/untouched.jar": b"payload not allowed"}, "unsafe")
    start("--must-reject-stage", unsafe)
    b = bytearray(d[1].read_bytes())
    b[120] ^= 1
    tamper = home / "changed.zip"
    tamper.write_bytes(b)
    start("--must-reject-tamper", (d[0], tamper))
    start("--must-reject-url", signed(D, image(D), "query-alias", "?download=1"))
    start("--must-reject-url", signed(D, image(D), "wrong-version", "/Wither-"+E+"-linux-x64-update.zip"))
    unchanged(A)
    start("--upgrade", d)
    wait(lambda: version() == f"Wither {D}" and any(not (p.parent / "worker.lock").exists() for p in home.glob(".wither-update-*/ready")),
         "direct A→D did not restart")
    unchanged(D)
    ready = set(home.glob(".wither-update-*/ready"))
    start("--must-not-downgrade", signed(A, image(A), "old"))
    unchanged(D)

    broken = signed(E, image(E, failure=True), "broken")
    start("--upgrade", broken)
    wait(lambda: any(p not in {x.parent for x in ready} and (p / "closed").is_file() and
                     not (p / "worker.lock").exists() for p in home.glob(".wither-update-*")),
         "D→E failing startup did not complete rollback")
    unchanged(D)
    start("--upgrade", e)
    wait(lambda: version() == f"Wither {E}" and len(set(home.glob(".wither-update-*/ready"))-ready)==1,
         "D→E healthy update did not restart")
    unchanged(E)
    print("PASS A→D direct, D→E rollback then success, tamper, downgrade, unowned/manual, protected profile.")
