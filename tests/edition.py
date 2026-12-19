# SPDX-License-Identifier: GPL-2.0-only
"""Release checks for the BIOS image, removable UEFI image and user-facing features."""

import argparse
import gzip
import hashlib
import os
import re
import statistics
import struct
from pathlib import Path
from tempfile import TemporaryDirectory
from zlib import crc32

from smoke import MEDIA, ROOT, VM, check, checks

if not __debug__:
    raise SystemExit("Run tests with Python assertions enabled")

USB = MEDIA / "Aster12-UEFI.img"


def validate_layout():
    data = USB.read_bytes()
    print("Removable image SHA-256", hashlib.sha256(data).hexdigest())
    for off in (512, len(data) - 512):
        h = bytearray(data[off : off + 92])
        assert h[:8] == b"EFI PART"
        expected = struct.unpack_from("<I", h, 16)[0]
        struct.pack_into("<I", h, 16, 0)
        assert crc32(h) == expected
        table, entries, width, expected = struct.unpack_from("<QIII", h, 72)
        region = data[table * 512 : table * 512 + width * entries]
        assert crc32(region) == expected
        start, end = struct.unpack_from("<QQ", region, 32)
        assert start == 2048 and end == 129023
    check(True, "Both GPT headers and both partition arrays match their checksums")
    volume = data[start * 512 : (end + 1) * 512]
    reserved = struct.unpack_from("<H", volume, 14)[0]
    nfat = struct.unpack_from("<I", volume, 36)[0]
    pos = (reserved + 2 * nfat) * 512
    assert volume[reserved * 512 : (reserved + nfat) * 512] == volume[(reserved + nfat) * 512 : pos]
    assert volume[pos + 32 : pos + 43] == b"EFI        "
    assert volume[pos + 512 + 64 : pos + 512 + 75] == b"BOOT       "
    assert volume[pos + 1024 + 64 : pos + 1024 + 75] == b"BOOTX64 EFI"
    efi = (ROOT / "build" / "BOOTX64.EFI").read_bytes()
    kernel = (ROOT / "build" / "kernel.bin").read_bytes()
    iso = (MEDIA / "Aster12.iso").read_bytes()
    check(
        volume[pos + 1536 : pos + 1536 + len(efi)] == efi
        and kernel in efi
        and iso[25 * 2048 : 25 * 2048 + len(kernel)] == kernel,
        "Both boot paths contain the identical kernel",
    )


def run(qemu, tmp, firmware):
    validate_layout()
    test_disk = tmp / "test.disk"
    # This fixture came from the shipped 0.1.0 ISO and a new blank disk.
    payload = gzip.decompress((ROOT / "tests/fixtures/v1.disk.gz").read_bytes())
    assert (
        hashlib.sha256(payload).hexdigest()
        == "02ff49f2185fd24e9dc5a41efd5abaa5103a4e3c0470cf10192f84639a7a9b1f"
    )
    test_disk.write_bytes(payload)
    with VM(qemu, tmp, "upgrade", test_disk) as vm:
        vm.key("f4")
        vm.submit("cat old.txt")
        vm.shot("legacy")
        check(
            vm.has_text(326, 214, "from aster 01", 6, 0xDCE7F9),
            "A document written by the original 0.1.0 release was readable",
        )
        vm.submit("append old.txt now 02")
        vm.wait_for("committed generation 2")
        vm.key("f12")
        vm.key("r")
        vm.wait_for("Aster desktop ready", count=2)
        vm.key("f4")
        vm.submit("cat old.txt")
        vm.shot("upgraded")
        check(
            vm.has_text(326, 214, "from aster 01", 6, 0xDCE7F9)
            and vm.has_text(326, 234, "now 02", 6, 0xDCE7F9),
            "The older disk retained both lines after an edit and a reboot",
        )
    test_disk.write_bytes((MEDIA / "Blank.disk").read_bytes())
    with VM(qemu, tmp, "edit", test_disk) as vm:
        vm.key("ctrl-n")
        vm.type("asterx")
        vm.key("ctrl-z")
        vm.shot("undo")
        check(
            vm.has_text(324, 229, "aster", 6, 0x12213A)
            and not vm.has_text(324, 229, "asterx", 6, 0x12213A),
            "Notes undoes an edit",
        )
        vm.key("ctrl-y")
        vm.shot("redo")
        check(vm.has_text(324, 229, "asterx", 6, 0x12213A), "Notes redoes the same edit")
        vm.key("ctrl-z")
        vm.key("ctrl-s")
        vm.submit("one.txt")
        vm.wait_for("committed generation 1")
        vm.key("ctrl-shift-s")
        vm.submit("two.txt")
        vm.wait_for("committed generation 2")
        vm.key("f2")
        for _ in range(4):
            vm.key("down")
        vm.key("ctrl-r")
        vm.submit("one.txt")
        vm.shot("conflict")
        check(
            "committed generation 3" not in vm.log.read_text()
            and vm.has_text(454, 277, "Rename document", 4, 0x12213A),
            "A name collision kept both copies and the rename dialog open",
        )
        vm.key("esc")
        vm.key("ctrl-r")
        vm.submit("three.txt")
        vm.wait_for("committed generation 3")
        vm.key("f12")
        vm.key("r")
        vm.wait_for("Aster desktop ready", count=2)
        vm.key("f1")
        vm.type("hree")
        vm.shot("search")
        vm.key("ret")
        vm.shot("copy")
        check(
            vm.has_text(309, 177, "three.txt", 3, 0x12213A)
            and vm.has_text(324, 229, "aster", 6, 0x12213A),
            "Save a copy, rename, restart and search by substring retained the text",
        )
        vm.key("f1")
        vm.type("one.txt")
        vm.key("ret")
        vm.shot("original")
        check(vm.has_text(309, 177, "one.txt", 3, 0x12213A), "The original file was preserved")
    before = USB.read_bytes()
    with VM(qemu, tmp, "uefi", ram=256, firmware=firmware) as vm:
        log = vm.log.read_text()
        check(
            "UEFI GOP 1280x720" in log and "physical disk access disabled" in log,
            "Q35 and OVMF started the desktop from a USB mass storage device",
        )
        check(
            "PASS: kernel and user page permissions" in log and "Secure Boot unverified" in log,
            "Startup audit passed and the standard image reported unverified Secure Boot",
        )
        vm.shot("home")
        vm.key("f11")
        vm.shot("status")
        check(
            vm.has_text(476, 138, "System status", 4, 0x12213A),
            "The status page opened from the desktop",
        )
        vm.key("alt-f4")
        vm.key("f1")
        vm.type("cuts")
        vm.key("ret")
        vm.key("alt-left")
        vm.key("f4")
        vm.key("alt-right")
        vm.submit("probe")
        vm.wait_for("PASS: restricted calls and invalid destinations refused")
        vm.wait_for("PASS: user probe blocked")
        vm.submit("bench")
        vm.wait_for("primes below 1000000 = 78498")
        vm.submit("result")
        vm.shot("split")
        check(
            vm.has_text(31, 113, "Shortcuts.txt", 3, 0x12213A)
            and vm.has_text(665, 110, "Aster Shell", 6, 0x90BFFE),
            "Split view displayed live Notes and Terminal windows",
        )
        check(
            vm.has_text(665, 230, "Worker: idle", 6, 0xDCE7F9),
            "Restricted calls and a protected read were blocked while other apps ran",
        )
        vm.key("f9")
        vm.shot("clear")
        check(
            not vm.has_text(31, 113, "Shortcuts.txt", 3, 0x12213A),
            "Show desktop hid the window set",
        )
        vm.key("f9")
        vm.shot("restore")
        check(
            vm.has_text(31, 113, "Shortcuts.txt", 3, 0x12213A)
            and vm.has_text(665, 110, "Aster Shell", 6, 0x90BFFE),
            "Show desktop restored both snapped windows",
        )
        vm.key("alt-down")
        vm.key("f10")
        vm.shot("max")
        check(
            vm.has_text(29, 110, "Aster Shell", 6, 0x90BFFE),
            "Keyboard maximize restored a full-width terminal",
        )
        vm.submit("write ram.txt hello")
        vm.submit("cat ram.txt")
        vm.shot("volatile")
        check(
            vm.has_text(29, 330, "hello", 6, 0xDCE7F9)
            and "committed generation" not in vm.log.read_text(),
            "UEFI documents were available from RAM without disk commits",
        )
    check(USB.read_bytes() == before, "The removable image was unchanged after the session")
    print(len(checks), "edition checks passed")


def measure(qemu, tmp, firmware, trials=3):
    print("Cold VM process to serial desktop-ready marker. Host caches not flushed.")
    print("Each trial includes virtual firmware startup. QEMU TCG, one vCPU, no network.")
    print(
        "Memory is allocated from the Aster page pool. It excludes reserved memory, firmware, framebuffer and QEMU."
    )
    for name, ram, fw in [("BIOS", 64, None), ("UEFI", 256, firmware)]:
        times = []
        pages = []
        for i in range(trials):
            with VM(qemu, tmp, name + str(i), ram=ram, firmware=fw) as vm:
                times.append(vm.boot_seconds)
                log = vm.log.read_text()
                pages.append(int(re.search(r"allocated KiB at desktop (\d+)", log).group(1)))
                vm.key("f4", 0.25)
                vm.submit("echo ready")
                vm.shot("responsive")
                assert vm.has_text(326, 214, "ready", 6, 0xDCE7F9)
        print(f"{name} / {ram} MiB configured / {trials} launches")
        print("  Seconds", ", ".join(f"{t:.2f}" for t in times))
        print(f"  Median {statistics.median(times):.2f} s, page pool allocation {max(pages)} KiB")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--qemu", default=os.getenv("QEMU", "qemu-system-x86_64"))
    parser.add_argument("--ovmf", type=Path, default=Path(os.getenv("OVMF_DIR", "/usr/share/OVMF")))
    parser.add_argument("--output", type=Path)
    parser.add_argument("--benchmark", action="store_true")
    args = parser.parse_args()
    fw = args.ovmf / "OVMF_CODE_4M.fd", args.ovmf / "OVMF_VARS_4M.fd"
    for f in fw:
        if not f.is_file():
            parser.error(f"OVMF file missing: {f}")
    action = measure if args.benchmark else run
    if args.output:
        args.output.mkdir(parents=True)
        action(args.qemu, args.output.resolve(), fw)
    else:
        with TemporaryDirectory() as folder:
            action(args.qemu, Path(folder), fw)
