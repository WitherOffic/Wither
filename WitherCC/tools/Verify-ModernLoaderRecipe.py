#!/usr/bin/env python3
"""Verify two independent modern client installer outputs; emit an unsigned recipe."""
import argparse
import hashlib
import json
from pathlib import Path, PurePosixPath
import re
import sys
import urllib.request
import zipfile


class NoRedirect(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, *args, **kwargs):
        return None


def require(ok, message):
    if not ok:
        raise ValueError(message)


def digest(path, algorithm, limit=256 << 20):
    require(path.is_file() and 0 < path.stat().st_size <= limit, f"invalid file size: {path.name}")
    result = hashlib.new(algorithm)
    count = 0
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            count += len(chunk)
            require(count <= limit, f"file too large: {path.name}")
            result.update(chunk)
    require(path.stat().st_size == count, f"file changed: {path.name}")
    return count, result.hexdigest()


def safe_path(root, relative):
    require(isinstance(relative, str) and bool(re.fullmatch(r"[A-Za-z0-9._+/-]+", relative)),
            "invalid artifact path")
    path = PurePosixPath(relative)
    require(not path.is_absolute() and all(part not in ("", ".", "..") for part in relative.split("/")),
            "unsafe artifact path")
    result = root.joinpath(*path.parts)
    require(result.resolve(strict=True) == result and result.is_relative_to(root), "redirected artifact")
    return result


def artifact(spec):
    require(isinstance(spec, str), "missing installer output")
    match = re.fullmatch(r"\[([A-Za-z0-9_]+(?:\.[A-Za-z0-9_]+)*):([A-Za-z0-9_-]+):"
                         r"([0-9][A-Za-z0-9._-]{0,80}):([A-Za-z0-9_-]+)\]", spec)
    require(match is not None, "unsupported generated artifact coordinate")
    group, name, version, kind = match.groups()
    return f"libraries/{group.replace('.', '/')}/{name}/{version}/{name}-{version}-{kind}.jar"


def doc(z, name):
    members = [x for x in z.infolist() if x.filename == name]
    require(len(members) == 1 and members[0].file_size <= (2 << 20), f"invalid installer entry: {name}")
    return z.read(members[0])


def installed_root(evidence, name):
    require(re.fullmatch(r"[A-Za-z0-9_-]+", name) is not None, "use a single evidence subdirectory name")
    path = safe_path(evidence, name)
    require(path.is_dir(), "missing installer output directory")
    return path


def public_bytes(opener, url, maximum):
    request = urllib.request.Request(url, headers={"User-Agent": "WitherRecipeVerifier/1.0"})
    with opener.open(request, timeout=20) as response:
        payload = response.read(maximum + 1)
    require(0 < len(payload) <= maximum, "official response exceeded size limit")
    return payload


def verify(args):
    game, build = args.minecraft, args.build
    require(re.fullmatch(r"1\.(?:1[7-9]|2[0-9])(?:\.[0-9]{1,3})?", game), "unsupported modern Minecraft format")
    require(re.fullmatch(r"[0-9]{2,3}\.[0-9]{1,3}\.[0-9]{1,6}", build), "unsupported modern loader build")
    neo = args.loader == "NeoForge"
    if neo:
        minor, patch, _ = build.split(".")
        require(game == f"1.{minor}" + (f".{patch}" if patch != "0" else ""), "NeoForge does not match Minecraft")
        coordinate = build
        base = f"https://maven.neoforged.net/releases/net/neoforged/neoforge/{coordinate}/neoforge-{coordinate}"
        algorithm = "sha256"
        version_id = f"neoforge-{build}"
    else:
        coordinate = f"{game}-{build}"
        base = f"https://maven.minecraftforge.net/net/minecraftforge/forge/{coordinate}/forge-{coordinate}"
        algorithm = "sha1"
        version_id = f"{game}-forge-{build}"
    evidence = args.evidence.resolve(strict=True)
    require(evidence.is_dir(), "missing evidence directory")
    run_a, run_b = (installed_root(evidence, name) for name in (args.run_a, args.run_b))
    require(run_a != run_b and not run_a.samefile(run_b), "two distinct installer outputs required")
    installer = safe_path(evidence, args.installer)
    size, vendor_actual = digest(installer, algorithm, 16 << 20)
    _, installer_sha256 = digest(installer, "sha256", 16 << 20)
    url = base + "-installer.jar"
    opener = urllib.request.build_opener(NoRedirect())
    vendor_expected = public_bytes(opener, url + "." + algorithm, 256).decode("ascii").strip().lower()
    require(re.fullmatch(r"[0-9a-f]{%d}" % len(vendor_actual), vendor_expected) and vendor_actual == vendor_expected,
            "official installer checksum mismatch")
    mojang = json.loads(public_bytes(opener, "https://piston-meta.mojang.com/mc/game/version_manifest_v2.json", 4 << 20))
    entries = [item for item in mojang["versions"] if item.get("id") == game and item.get("type") == "release"]
    require(len(entries) == 1, "Minecraft release absent from official manifest")
    entry = entries[0]
    require(re.fullmatch(r"https://(?:piston-meta|launchermeta)\.mojang\.com/v1/packages/[0-9a-f]{40}/[0-9.]+\.json",
                         entry["url"]) and re.fullmatch(r"[0-9a-f]{40}", entry["sha1"]), "invalid Mojang entry")
    stock_profile = public_bytes(opener, entry["url"], 2 << 20)
    require(hashlib.sha1(stock_profile).hexdigest() == entry["sha1"], "Mojang profile checksum mismatch")
    stock = json.loads(stock_profile)
    client = stock["downloads"]["client"]
    require(stock.get("id") == game and re.fullmatch(r"[0-9a-f]{40}", client["sha1"]), "invalid Mojang client")
    for root in (run_a, run_b):
        local = safe_path(root, f"versions/{game}/{game}.jar")
        require(digest(local, "sha1") == (client["size"], client["sha1"]), "Mojang client mismatch in evidence")
    with zipfile.ZipFile(installer) as z:
        version_bytes = doc(z, "version.json")
        version = json.loads(version_bytes)
        processors = json.loads(doc(z, "install_profile.json"))
    require(version.get("id") == version_id and version.get("inheritsFrom") == game and
            version.get("mainClass") == "cpw.mods.bootstraplauncher.BootstrapLauncher" and
            processors.get("minecraft") == game and processors.get("version") == version_id and
            processors.get("json") == "/version.json", "unsupported or mismatched installer schema")
    version_path = f"versions/{version_id}/{version_id}.json"
    for root in (run_a, run_b):
        installed = safe_path(root, version_path)
        require(installed.stat().st_size == len(version_bytes) and installed.read_bytes() == version_bytes,
                "installed profile differs from official installer")
    generated = {}
    seen = set()
    for key in ("MC_SLIM", "MC_EXTRA", "MC_SRG", "PATCHED"):
        relative = artifact(processors["data"][key]["client"])
        require(relative.casefold() not in seen, "duplicate generated artifact")
        seen.add(relative.casefold())
        a, b = [safe_path(root, relative) for root in (run_a, run_b)]
        require(not a.samefile(b), "hard-linked outputs are not independent")
        state = digest(a, "sha256")
        require(state == digest(b, "sha256"), f"non-reproducible output: {key}")
        if not neo and key != "MC_SRG":
            expected = processors["data"][key + "_SHA"]["client"]
            require(re.fullmatch(r"'[0-9a-f]{40}'", expected) and digest(a, "sha1")[1] == expected[1:-1],
                    f"Forge output does not match publisher SHA1: {key}")
        generated[key] = {"path": relative, "size": state[0], "sha256": state[1]}
    libraries = {}
    rows = version["libraries"]
    require(isinstance(rows, list) and 0 < len(rows) <= 256, "invalid library count")
    for row in rows:
        a = row["downloads"]["artifact"]
        relative = "libraries/" + a["path"]
        require(relative.endswith(".jar") and relative.casefold() not in seen and
                isinstance(a["size"], int) and re.fullmatch(r"[0-9a-f]{40}", a["sha1"]), "invalid library record")
        seen.add(relative.casefold())
        for root in (run_a, run_b):
            require(digest(safe_path(root, relative), "sha1") == (a["size"], a["sha1"]), f"library mismatch: {relative}")
        libraries[relative] = {"size": a["size"], "sha1": a["sha1"]}
    return {"schema": "wither-modern-client-recipe-v1", "loader": args.loader, "minecraft": game, "build": build,
            "installer": {"url": url, "size": size, "sha256": installer_sha256,
                          "publisherDigest": {"algorithm": algorithm, "value": vendor_expected}},
            "mojang": {"profileSha1": entry["sha1"], "clientSha1": client["sha1"], "clientSize": client["size"]},
            "profile": {"path": version_path, "sha256": hashlib.sha256(version_bytes).hexdigest()},
            "generated": generated, "libraries": libraries}


def cpp_record(recipe):
    installer = recipe["installer"]
    fields = [json.dumps(recipe[key]) for key in ("loader", "minecraft", "build")]
    fields += [str(installer["size"]), json.dumps(installer["sha256"])]
    lines = ["    {" + ",".join(fields) + ",{{"]
    for role, item in recipe["generated"].items():
        fields = [json.dumps(role), json.dumps(item["path"]), json.dumps(item["sha256"]), str(item["size"])]
        lines.append("        {" + ",".join(fields) + "},")
    lines.append("    }}},")
    return "\n".join(lines)


def main():
    parser = argparse.ArgumentParser(description=__doc__, epilog="Supply independently provisioned clean outputs. "
                                     "Unsigned stdout is CI evidence, not a runtime trust registry.")
    parser.add_argument("loader", choices=("Forge", "NeoForge"))
    parser.add_argument("minecraft")
    parser.add_argument("build")
    parser.add_argument("evidence", type=Path)
    parser.add_argument("installer", help="installer path relative to evidence")
    parser.add_argument("run_a", help="first fresh output subdirectory of evidence")
    parser.add_argument("run_b", help="second fresh output subdirectory of evidence")
    parser.add_argument("--format", choices=("json", "cpp-record"), default="json",
                        help="emit reviewed registry record only; never edits the registry")
    args = parser.parse_args()
    try:
        recipe = verify(args)
    except (ValueError, KeyError, TypeError, AttributeError, OSError, zipfile.BadZipFile) as exc:
        print(f"recipe refused: {exc}", file=sys.stderr)
        return 1
    print(cpp_record(recipe) if args.format == "cpp-record" else json.dumps(recipe, indent=2, sort_keys=True))
    return 0


if __name__ == "__main__":
    sys.exit(main())
