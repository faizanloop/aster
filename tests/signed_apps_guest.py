#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Boot the owner profile and the Words + Orbit disk from docs/APPS.md."""
import argparse
from pathlib import Path

from guest import Guest, disk_args, firmware


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--media", required=True, type=Path)
    parser.add_argument("--programs", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--stock", type=Path, help="also verify a stock profile rejects this disk")
    parser.add_argument("--qemu", default="qemu-system-x86_64")
    parser.add_argument("--ovmf", type=Path, help="repeat the launch checks in UEFI")
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=False)
    out = args.output.resolve()
    media = args.media.resolve()
    options = dict(extra=disk_args(args.programs.resolve(), "programs", True),
                   ram=192, boot_timeout=120)
    if args.stock:
        with Guest(args.qemu, out, "stock", iso=args.stock.resolve() / "Aster12.iso", **options) as vm:
            vm.wait_for("apps: untrusted signer")
            vm.key("f4")
            vm.run("exec words hello", "Application not found", "stock-reject", status=1)
            vm.run("app kit gcd 84 30", "gcd 6", "stock-built-in")
            vm.poweroff()
    boots = [("bios", None)]
    if args.ovmf:
        boots.append(("uefi", firmware(args.ovmf.resolve())))
    for mode, fw in boots:
        with Guest(args.qemu, out, mode, iso=media / "Aster12.iso", firmware=fw,
                   img=media / "Aster12-UEFI.img", **options) as vm:
            vm.wait_for("apps: verified Ed25519 catalog, entries 2")
            vm.key("f4")
            vm.line("apps ENGLISH")
            vm.expect(mode + "-search", "words   Console   Word counter")
            vm.line("appinfo orbit")
            vm.expect(mode + "-grant", "Window and focused input")
            vm.run("exec words this is a fine day", "Words = 5   Letters = 14   Longest = 4",
                   mode + "-words")
            vm.key("f1")
            vm.type_text("orbit")
            vm.key("ret")
            vm.wait_for("ELF /apps/orbit ready in ring 3")
            vm.expect(mode + "-orbit", "Orbit fractal explorer", color=0xf2f6ff, font=2, timeout=10)
            vm.key("q")
            vm.done(1)
            vm.expect(mode + "-closed", "Orbit frames drawn = 1")
            vm.line("open unknown")
            vm.expect(mode + "-unknown", "Use open files")
            vm.line("open reader")
            vm.key("d")
            vm.expect(mode + "-reader", "Aster Field Notes", color=0x19493d, font=4, timeout=8)
            vm.poweroff()


if __name__ == "__main__":
    main()
