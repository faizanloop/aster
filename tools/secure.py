#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Sign a separate UEFI test image for an isolated OVMF VM.

This tool never accesses the machine's firmware variables. The self-signed
test certificate is only for an Aster test VM. Verify its fingerprint
independently before trusting it. Do not enroll it on a physical machine.
"""
import argparse
import hashlib
import json
import struct
import uuid
from pathlib import Path
import shutil
import subprocess
import sys
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[1]
CERT = "Aster12-VM.crt"
STICK = "Aster12-UEFI-Secure.img"


def run(*args):
    subprocess.run([str(arg) for arg in args], check=True, stdout=subprocess.DEVNULL)


def verify_store(records, certificate):
    """Check the actual signature lists, not the key generator's messages."""
    der = subprocess.check_output(["openssl", "x509", "-in", certificate, "-outform", "DER"])
    entries = json.loads(records.read_text(encoding="utf-8"))["variables"]
    x509 = uuid.UUID("a5c059a1-94e4-4aa7-87b5-ab155c2bf072").bytes_le
    for name in ("PK", "KEK", "db"):
        matches = [bytes.fromhex(e["data"]) for e in entries if e["name"] == name]
        if (len(matches) != 1 or matches[0][:16] != x509 or len(matches[0]) != 44+len(der)
            or struct.unpack_from("<III", matches[0], 16) != (44+len(der), 0, 16+len(der))
            or matches[0][44:] != der):
            raise ValueError("Unexpected firmware trust entry in " + name + ". Use blank OVMF variables.")


def variables(template, certificate, output):
    """Prepare one fresh VM-only OVMF store without host key enrollment."""
    if output.exists() or output.is_symlink():
        raise ValueError("Choose a fresh path for the VM variable store")
    # Explicit enrollment avoids the platform key convenience command's
    # additional vendor KEKs. Validate the result before using it in QEMU.
    guid = "42ddbd59-ef23-40d6-9bcc-c4c1fd162b9e"
    with TemporaryDirectory(prefix="aster-vars-") as tmp:
        records = Path(tmp)/"keys.json"
        pending = Path(tmp)/"new.fd"
        run("virt-fw-vars", "--input", template, "--output", pending,
            "--set-pk", guid, certificate, "--add-kek", guid, certificate,
            "--add-db", guid, certificate, "--sb", "--output-json", records)
        verify_store(records, certificate)
        with pending.open("rb") as src, output.open("xb") as dst:
            shutil.copyfileobj(src, dst)



def sign(source, out, key=None, cert=None):
    if out.exists() or out.is_symlink():
        raise ValueError("Choose a new output directory")
    if bool(key) != bool(cert):
        raise ValueError("Supply both --key and --cert, or omit both for a disposable VM identity")
    if not source.is_file():
        raise ValueError("Build BOOTX64.EFI with make first")
    with TemporaryDirectory(prefix="aster-efi-") as tmp:
        work = Path(tmp)
        if not key:
            key, cert = work / "test.key", work / "test.crt"
            run("openssl", "req", "-new", "-x509", "-newkey", "rsa:3072", "-keyout", key,
                "-out", cert, "-sha256", "-nodes", "-days", "730",
                "-subj", "/CN=Aster 12 isolated VM test/")
        binary = work / "BOOTX64.EFI"
        run("sbsign", "--key", key, "--cert", cert, "--output", binary, source)
        run("sbverify", "--cert", cert, binary)
        run(sys.executable, ROOT / "tools" / "uefi_image.py", binary, work / STICK)
        # Re-encode the public X.509 certificate. Never copy a PEM bundle
        # that may also contain private key material into a distributable.
        run("openssl", "x509", "-in", cert, "-out", work / CERT)
        der = subprocess.check_output(["openssl", "x509", "-in", work / CERT, "-outform", "DER"])
        fingerprint = hashlib.sha256(der).hexdigest()
        print("VM certificate SHA-256", fingerprint)
        out.mkdir(parents=True)
        for name in (CERT, STICK):
            with (work / name).open("rb") as src, (out / name).open("xb") as dst:
                shutil.copyfileobj(src, dst, 1024*1024)
        with (out / "VM-IDENTITY.txt").open("x", encoding="ascii") as f:
            f.write("Self-signed UEFI test identity for a disposable Aster VM only.\n"
                    "Never install this certificate in physical firmware.\n"
                    f"DER certificate SHA-256  {fingerprint}\n"
                    f"Original EFI SHA-256     {hashlib.sha256(source.read_bytes()).hexdigest()}\n")
        print("Signed VM media created in", out)


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--efi", type=Path, default=ROOT / "build/BOOTX64.EFI")
    p.add_argument("--out", type=Path, default=ROOT / "media/Secure")
    p.add_argument("--key", type=Path, help="private UEFI signing key outside the source tree")
    p.add_argument("--cert", type=Path, help="matching public X.509 certificate in PEM format")
    args = p.parse_args()
    try:
        sign(args.efi, args.out, args.key, args.cert)
    except (ValueError, OSError, subprocess.CalledProcessError) as exc:
        p.exit(1, f"Could not create signed VM media. {exc}\n")
