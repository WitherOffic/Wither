#!/usr/bin/env python3
"""Make separate, unsigned Linux portable TAR.GZ and updater ZIP from a fresh release tree."""
import argparse
import hashlib
import os
from pathlib import Path
import re
import shutil
import stat
import subprocess
import tarfile
import tempfile
import zipfile

p = argparse.ArgumentParser(description=__doc__)
p.add_argument("runtime", type=Path)
p.add_argument("version")
p.add_argument("output", type=Path)
p.add_argument("--allow-unconfigured-qa", action="store_true", help="Make PRIVATE QA archives without the production updater configuration")
a = p.parse_args()
if not re.fullmatch(r"(?:0|[1-9][0-9]{0,8})(?:\.(?:0|[1-9][0-9]{0,8})){2}", a.version):
    p.error("Expected a strict numeric Wither version")
if a.runtime.is_symlink() or a.output.is_symlink():
    p.error("Do not supply linked directories")
root = a.runtime.resolve(strict=True)
output = a.output.resolve()
if output == root or output.is_relative_to(root):
    p.error("Output must be outside the prepared runtime")
if not root.is_dir():
    p.error("Expected the fresh runtime assembled by the Linux packager")
marker = "WitherPortableLinux.version"
conf = b"[Paths]\nPrefix=..\nLibraries=lib\nPlugins=plugins\nQmlImports=qml\n"
minimum = {"bin/Wither", "bin/qt.conf", "lib/libQt6Core.so.6", "lib/libQt6Gui.so.6",
           "lib/libQt6Network.so.6", "lib/libQt6Qml.so.6", "lib/libQt6Quick.so.6",
           "lib/libQt6QuickControls2.so.6", "plugins/platforms/libqxcb.so",
           "qml/QtQuick/qmldir", "qml/QtQuick/Controls/Basic/qmldir"}
def allows(rel, folder):
    parts = rel.split("/")
    top, leaf = parts[0],parts[-1]
    suffix = leaf.split(".")[-1]
    if len(parts)==1:
        return top in ({"bin","lib","plugins","qml","translations","demo","licenses"} if folder else {"README-Linux.txt"})
    if top=="bin": return not folder and len(parts)==2 and leaf in {"Wither","qt.conf"}
    if top=="lib": return not folder and len(parts)==2 and re.fullmatch(r"libQt6[A-Za-z0-9_]+[.]so[.]6",leaf)
    if top=="plugins": return len(parts)==2 if folder else len(parts)==3 and suffix=="so"
    if top=="qml": return folder or (len(parts)>=3 and (leaf=="qmldir" or suffix in {"so","qml","qmltypes","js","mjs","json","png","svg","qsb","metainfo"}))
    if top=="demo": return not folder and len(parts)==2 and leaf in {"instances.json","library-reference.json"}
    if top in {"licenses","translations"}: return not folder and len(parts)==2 and suffix==("txt" if top=="licenses" else "qm")
    return False

rows = sorted(root.rglob("*"))
files = set()
total = 0
seen = set()
if len(rows)>9999:
    p.error("Too many runtime entries")
for entry in rows:
    relative = entry.relative_to(root).as_posix()
    info = entry.lstat()
    folder = stat.S_ISDIR(info.st_mode)
    if (relative.casefold() in seen or
        any(not re.fullmatch(r"[A-Za-z0-9._ @+()-]+", part) or part.startswith(".") for part in relative.split("/")) or
        not (folder or stat.S_ISREG(info.st_mode)) or not allows(relative, folder)):
        p.error("Unexpected runtime entry: "+relative)
    seen.add(relative.casefold())
    if not folder:
        total += info.st_size
        if not info.st_nlink==1 or info.st_size>192*1024*1024 or total>1024*1024*1024:
            p.error("Invalid or oversized runtime payload: "+relative)
        files.add(relative)
if not minimum.issubset(files) or (root / "bin/qt.conf").read_bytes().strip()!=conf.strip():
    p.error("Incomplete runtime or wrong Linux Qt layout")
exe = root / "bin/Wither"
with exe.open("rb") as f: elf=f.read(64)
if (len(elf)!=64 or elf[:7]!=b"\x7fELF\x02\x01\x01" or int.from_bytes(elf[18:20],"little")!=62 or
    not os.access(exe,os.X_OK)):
    p.error("Expected an executable Linux x86_64 Wither")
probe_env = {k:v for k,v in os.environ.items() if not k.startswith(("LD_","QT_","QML"))}
runtime_version = subprocess.check_output([exe, "--version"], env=probe_env, timeout=10)
if runtime_version != f"Wither {a.version}\n".encode():
    p.error("Prepared launcher version differs from the requested release")
if not a.allow_unconfigured_qa:
    checked=subprocess.run([exe, "--linux-production-update-config"], capture_output=True, env=probe_env, timeout=10)
    approved_modes = {
        b"Wither Linux production updater https://witherlauncher.top/updates/linux-x64/stable.json\n",
        b"Wither Linux GitHub updater https://api.github.com/repos/WitherOffic/Wither/releases/latest\n",
    }
    if checked.returncode or checked.stdout not in approved_modes:
        p.error("Production packaging requires a release built with the official GitHub updater or the legacy signed update channel")
output.mkdir(parents=True,exist_ok=True)
manual = output/"Wither-linux-x64.tar.gz"
update = output/"Wither-linux-x64-update.zip"
if manual.exists() or update.exists():
    p.error("Refusing to overwrite an existing package")
with tempfile.TemporaryDirectory(prefix=".wither-package-",dir=output) as temp:
    temp=Path(temp)
    tree=temp/"tree"
    shutil.copytree(root,tree)
    (tree/marker).write_bytes(f"WitherCC.LinuxPortable.v1\n{a.version}\n".encode())
    (tree/"README-Linux.txt").write_text(
        f"Wither {a.version} for Linux x64\n\n"
        "Extract the manual package to a new, writable directory in your home folder.\n"
        "Run bin/Wither without sudo. Keep all player data outside the launcher runtime.\n"
        "The separate update ZIP is for the launcher; do not extract it over a running app.\n",
        encoding="utf-8", newline="\n",
    )
    (tree/"bin/Wither").chmod(0o755)
    # Canonicalize empty directories so manual TAR and staged ZIP inventory agree.
    for folder in sorted((p for p in tree.rglob("*") if p.is_dir()),reverse=True):
        if not any(folder.iterdir()):
            folder.rmdir()
    with (tree/"WitherRuntimeInventory.sha256").open("w",encoding="ascii",newline="\n") as inventory:
        inventory.write("WitherCC.LinuxInventory.v1\n")
        for entry in sorted(tree.rglob("*")):
            if entry.is_file() and entry.name!="WitherRuntimeInventory.sha256":
                with entry.open("rb") as f:
                    sha=hashlib.file_digest(f,"sha256").hexdigest()
                inventory.write(f"{sha} {entry.relative_to(tree).as_posix()}\n")
    with tarfile.open(temp/manual.name,"w:gz") as f:
        for name in sorted(tree.iterdir()):
            f.add(name,arcname=name.name)
    with zipfile.ZipFile(temp/update.name,"w",compression=zipfile.ZIP_DEFLATED,compresslevel=6,strict_timestamps=False) as z:
        for entry in sorted(tree.rglob("*")):
            if entry.is_file():
                z.write(entry,entry.relative_to(tree).as_posix())
    (temp/manual.name).rename(manual)
    (temp/update.name).rename(update)
print("Created manual portable TAR.GZ and separate Linux x64 update ZIP")
