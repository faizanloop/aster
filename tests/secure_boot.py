# SPDX-License-Identifier: GPL-2.0-only
"""Verify the signed image and two negative controls with OVMF.

Only disposable copies of OVMF variables are written. The same public
certificate and templates are used in all three independent QEMU boots.
"""
import argparse
import os
from pathlib import Path
import struct
import subprocess
import sys
from tempfile import TemporaryDirectory
import time

from guest import Guest
from smoke import ROOT, MEDIA, check, checks

sys.path.insert(0,str(ROOT/"tools"))
import secure


def denied(log):
    return any(
        "USB" in line
        and "failed to load" in line
        and ("Access Denied" in line or "Security Violation" in line)
        for line in log.splitlines()
    )


def negative(qemu, tmp, evidence, firmware, stick, case):
    vars_file = tmp / f"{case}.fd"
    vars_file.write_bytes(firmware[1].read_bytes())
    log = evidence / f"secure-{case}.log"
    cmd = [
        qemu, "-machine", "q35,smm=on", "-m", "256", "-accel", "tcg", "-cpu", "max",
        "-nic", "none", "-global", "driver=cfi.pflash01,property=secure,value=on",
        "-display", "none", "-serial", "file:" + str(log), "-monitor", "none", "-no-reboot",
        "-drive", "if=pflash,format=raw,readonly=on,file=" + str(firmware[0]),
        "-drive", "if=pflash,format=raw,file=" + str(vars_file),
        "-device", "qemu-xhci",
        "-drive", "file=" + str(stick) + ",format=raw,if=none,id=stick,readonly=on",
        "-device", "usb-storage,drive=stick,bootindex=1",
    ]
    vm = subprocess.Popen(cmd)
    try:
        until = time.monotonic() + 30
        text = ""
        while vm.poll() is None and time.monotonic() < until:
            time.sleep(.1)
            text = log.read_text(errors="replace") if log.exists() else ""
            if "Aster desktop ready" in text or denied(text):
                break
        if not denied(text) or "Aster desktop ready" in text:
            raise AssertionError("No explicit firmware refusal\n" + text[-1500:])
        check(True, "Secure Boot explicitly refused the " + case + " image")
    finally:
        if vm.poll() is None:
            vm.terminate()
        vm.wait(timeout=5)


def check_media(folder, tmp):
    stick = folder / secure.STICK
    cert = folder / secure.CERT
    volume = bytearray(stick.read_bytes())
    # The boot image builder writes BOOTX64.EFI contiguously in cluster 5.
    directory = volume.index(b"BOOTX64 EFI")
    assert struct.unpack_from("<H",volume,directory+26)[0] == 5
    size = struct.unpack_from("<I",volume,directory+28)[0]
    start = (directory // 512 + 1)*512
    assert volume[start:start+2] == b'MZ'
    binary = tmp / "application.efi"
    binary.write_bytes(volume[start:start+size])
    subprocess.run(["sbverify", "--cert", cert, binary], check=True)
    check(True, "Authenticode signature matches the supplied VM certificate")
    kernel = (ROOT/"build/kernel.bin").read_bytes()
    location = volume.index(kernel,start,start+size)
    pack = (ROOT/"build/Apps.pack").read_bytes()
    assert volume.find(pack,start,start+size) >= 0
    check(True, "Signed executable contains the exact kernel and application volume from this build")
    # Leave the FAT data, PE headers and valid signature blob intact. Modify
    # only a byte of the kernel in a private copy. The firmware must reject it.
    volume[location + len(kernel) - 1] ^= 1
    corrupt = tmp / "changed.img"
    corrupt.write_bytes(volume)
    binary.write_bytes(volume[start:start+size])
    rc = subprocess.run(["sbverify","--cert",cert,binary], capture_output=True).returncode
    check(rc != 0, "The one-byte change invalidated the signature")
    return corrupt


def exercise(qemu, fw, tmp, out, folder, media=MEDIA, micropython=False):
    if not folder:
        folder = tmp / "signed"
        secure.sign(ROOT / "build/BOOTX64.EFI", folder)
    changed = check_media(folder, tmp)
    template = tmp / "enrolled.fd"
    secure.variables(fw / "OVMF_VARS_4M.fd", folder / secure.CERT, template)
    variables = tmp / "readback.json"
    subprocess.run(["virt-fw-vars", "--input", template, "--output-json", variables], check=True)
    secure.verify_store(variables, folder / secure.CERT)
    check(True, "PK, KEK and db contain only the single Aster VM certificate")
    firmware = (fw / "OVMF_CODE_4M.secboot.fd", template)
    with Guest(qemu, out, "secure-signed", firmware=firmware, img=folder/secure.STICK,
               cpu="max", ram=256, secure=True, boot_timeout=120) as v:
        v.wait_for("UEFI reports Secure Boot active")
        check(True, "Signed media reached Aster with firmware Secure Boot active")
        v.key("f4")
        alias = "py" if micropython else "python"
        v.run(alias + ' print("signed boot",sum(i*i for i in range(1,25)))',
              'signed boot 4900', "signed-python")
        v.poweroff()
    negative(qemu, tmp, out, firmware, media/"Aster12-UEFI.img", "unsigned")
    negative(qemu, tmp, out, firmware, changed, "modified")
    other = tmp / "other"
    secure.sign(ROOT / "build/BOOTX64.EFI", other)
    negative(qemu, tmp, out, firmware, other/secure.STICK, "untrusted-signer")


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--qemu", default=os.getenv("QEMU", "qemu-system-x86_64"))
    p.add_argument("--ovmf", type=Path, default=Path(os.getenv("OVMF_DIR", "/usr/share/OVMF")))
    p.add_argument("--secure-dir", type=Path, help="Test this VM image and public certificate")
    p.add_argument("--evidence", type=Path)
    p.add_argument("--media", type=Path, default=MEDIA)
    p.add_argument("--micropython", action="store_true")
    args = p.parse_args()
    with TemporaryDirectory() as tmp:
        out = (args.evidence or Path(tmp)).resolve()
        out.mkdir(parents=True, exist_ok=True)
        exercise(args.qemu, args.ovmf, Path(tmp), out, args.secure_dir, args.media, args.micropython)
    print(len(checks), "checks passed")
