#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Power cycles and damage recovery for the v2 store. No host disks."""
import argparse
from pathlib import Path
import sys
from tempfile import TemporaryDirectory
from guest import Guest, firmware
from smoke import ROOT, MEDIA, check, checks

sys.path.insert(0, str(ROOT / "tools"))
import home


def test(qemu, ovmf, work):
    path = work / "workspace.disk"
    path.write_bytes((MEDIA / "Workspace.disk").read_bytes())
    with Guest(qemu, work, "home-bios", drive=path, ram=96) as vm:
        vm.wait_for("mounted generation 0")
        vm.key("f4")
        vm.line("write record.js const n=59")
        vm.wait_for("committed generation 1")
        vm.line('append record.js console.log("result",n*13)')
        vm.wait_for("committed generation 2")
        vm.poweroff()
    before = path.read_bytes()
    saved, warnings = home.inspect(before)
    check(not warnings and saved.generation == 2 and
          saved.files["record.js"] == b'const n=59\nconsole.log("result",n*13)', "Exact BIOS snapshot")
    with Guest(qemu, work, "home-uefi", home=path, firmware=firmware(ovmf), ram=256) as vm:
        vm.wait_for("mounted generation 2")
        vm.key("f4")
        vm.run("run record.js", "result 767", "persisted-bios-to-uefi")
        vm.line('write record.js console.log("next",31*29)')
        vm.wait_for("committed generation 3")
        vm.poweroff()
    after = path.read_bytes()
    changes = [i for i in range(home.V2 // 512) if before[512*i:512*i+512] != after[512*i:512*i+512]]
    check(len(changes) <= 10 and 0 not in changes, f"Single update changed {len(changes)} sectors and preserved label")
    with Guest(qemu, work, "home-reopen", home=path, ram=64) as vm:
        vm.wait_for("mounted generation 3")
        vm.key("f4")
        vm.run("run record.js", "next 899", "persisted-uefi-to-bios")
    # The previous index still points to the other copy after a torn or corrupt data write.
    bad = bytearray(after)
    bad[home.data_offset(2, 1)] ^= 1
    path.write_bytes(bad)
    saved, warnings = home.inspect(bad)
    check(len(warnings) == 1 and saved.generation == 2, "Host reader rejected corrupt newest file")
    with Guest(qemu, work, "corrupt-data", drive=path) as vm:
        vm.wait_for("recovered valid snapshot")
        vm.wait_for("mounted generation 2")
        vm.key("f4")
        vm.run("run record.js", "result 767", "data-fallback")
    bad[8*512+485] ^= 1
    path.write_bytes(bad)
    with Guest(qemu, work, "corrupt-both", home=path) as vm:
        vm.wait_for("store: damaged, read-only")
        vm.key("f4")
        vm.line("write refuse.txt bad")
    check(path.read_bytes() == bad, "Two invalid snapshots caused no disk writes")
    # Simulate loss before the new header reached stable storage.
    torn = bytearray(after)
    torn[24*512:25*512] = before[24*512:25*512]
    path.write_bytes(torn)
    with Guest(qemu, work, "torn-index", home=path) as vm:
        vm.wait_for("mounted generation 2")
    check(path.read_bytes() == torn, "Torn index rolled back without modifying evidence")
    text = b"# comment data\n" * 2050 + b'print("long",19*89)'
    files = {f"field{i}.txt": f"record{i}".encode() for i in range(63)}
    files["last.py"] = text
    full = home.build(files)
    path.write_bytes(full)
    with Guest(qemu, work, "large-document", home=path, ram=96) as vm:
        vm.wait_for("mounted generation 1")
        vm.key("f4")
        vm.run("run last.py", "long 1691", "large-python")
        vm.line("write extra.txt should-fail")
        vm.save("full-store")
    check(path.read_bytes() == full, "All 64 slots persisted, full disk unchanged")
    wrong = bytearray(before)
    wrong[15] = ord("1")
    path.write_bytes(wrong)
    with Guest(qemu, work, "wrong-label", home=path) as vm:
        vm.wait_for("store: RAM session")
        vm.key("f4")
        vm.line("write extra.txt session")
    check(path.read_bytes() == wrong, "Mismatched disk size and label ignored")
    path.unlink()


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("--qemu", default="qemu-system-x86_64")
    ap.add_argument("--ovmf", type=Path, default="/usr/share/OVMF")
    ap.add_argument("--evidence", type=Path)
    args = ap.parse_args()
    with TemporaryDirectory() as temp:
        work = args.evidence or Path(temp)
        work.mkdir(exist_ok=True, parents=True)
        test(args.qemu, args.ovmf, work)
    print(len(checks), "checks passed")
