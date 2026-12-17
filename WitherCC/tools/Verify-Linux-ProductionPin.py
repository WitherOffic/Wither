"""Reject absent or unapproved production update public keys before building."""
import hashlib
from pathlib import Path
import re
import subprocess
import sys

pin_file, candidate, openssl = sys.argv[1:]
lines = [line.strip() for line in Path(pin_file).read_text(encoding="ascii").splitlines()
         if line.strip() and not line.lstrip().startswith("#")]
if len(lines) != 1 or not re.fullmatch(r"[a-f0-9]{64}", lines[0]):
    sys.exit("No independently approved production Linux updater SPKI fingerprint")
if not re.fullmatch(r"[0-9A-Fa-f]{182}", candidate):
    sys.exit("Expected the complete hexadecimal DER P-256 public SPKI")
spki = bytes.fromhex(candidate)
prefix = bytes.fromhex("3059301306072a8648ce3d020106082a8648ce3d03010703420004")
if not spki.startswith(prefix) or hashlib.sha256(spki).hexdigest() != lines[0]:
    sys.exit("Provided Linux updater public SPKI is not the approved pinned key")
verified = subprocess.run([openssl, "pkey", "-pubin", "-inform", "DER", "-pubcheck", "-noout"],
                          input=spki, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=10)
if verified.returncode:
    sys.exit("Approved updater SPKI does not contain a valid P-256 point")
