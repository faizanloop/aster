#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Collect a local, path-free QEMU report. No network or publication."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import time

ROOT = Path(__file__).resolve().parents[1]


def identify(command, pattern):
    try:
        proc = subprocess.run(command, capture_output=True, timeout=10, cwd=ROOT)
    except (OSError, subprocess.TimeoutExpired):
        return None
    match = re.search(pattern, proc.stdout.decode(errors="replace"))
    return match.group(1) if not proc.returncode and match else None


def measure(media, firmware, qemu, ovmf):
    uefi = firmware == "uefi"
    image = media / ("Aster12-UEFI.img" if uefi else "Aster12.iso")
    if image.is_symlink() or not image.is_file():
        return {"result": "missing or invalid image"}
    try:
        with image.open("rb") as stream:
            digest = hashlib.file_digest(stream, "sha256").hexdigest()
    except OSError:
        return {"result": "unreadable image"}
    command = [sys.executable, str(ROOT/"tools/run.py"), "--lite", "--check",
               "--accel", "tcg", "--media", str(media), "--qemu", qemu]
    if uefi:
        command += ["--uefi", "--ovmf", str(ovmf)]
    start = time.monotonic()
    try:
        proc = subprocess.run(command, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        result = "pass" if proc.returncode == 0 else "check failed"
    except OSError:
        result = "launcher unavailable"
    return {"result": result, "sha256": digest,
            "launcher_seconds": round(time.monotonic()-start, 3)}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--profile", choices=["core","studio","developer"], default="core")
    parser.add_argument("--ovmf", type=Path, default=os.getenv("OVMF_DIR","/usr/share/OVMF"))
    parser.add_argument("--qemu", default=os.getenv("QEMU","qemu-system-x86_64"))
    args = parser.parse_args()
    media = ROOT/"media"/("workshop-"+args.profile)
    report = {"profile": args.profile, "accel": "tcg",
              "checkout": identify(["git","rev-parse","HEAD"],r"^([0-9a-f]{40,64})$"),
              "qemu": identify([args.qemu,"--version"],r"version ([0-9.]+)")}
    for mode in ("bios", "uefi"):
        report[mode] = measure(media, mode, args.qemu, args.ovmf)
    print(json.dumps(report, indent=2))
    return int(any(report[m]["result"] != "pass" for m in ("bios","uefi")))


if __name__ == "__main__":
    sys.exit(main())
