#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Exercise the keyboard-only Files workflow in a disposable QEMU guest."""
import argparse
from pathlib import Path
import sys
from tempfile import TemporaryDirectory

from guest import Guest, firmware

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from home import build, inspect

INK = 0x1A2828
MUTED = 0x4E605B


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--qemu", default="qemu-system-x86_64")
    ap.add_argument("--media", type=Path, required=True)
    ap.add_argument("--output", type=Path, required=True)
    ap.add_argument("--ovmf", type=Path)
    args = ap.parse_args()
    args.output.mkdir(parents=True, exist_ok=False)
    media = args.media.resolve()
    payloads = {f"page{i:02d}.txt": f"record {i}\n".encode() for i in range(12)}
    opts = dict(iso=media / "Aster12.iso", home=None, boot_timeout=120, ram=256)
    if args.ovmf:
        opts.update(firmware=firmware(args.ovmf.resolve()), img=media / "Aster12-UEFI.img")
    with TemporaryDirectory() as tmp:
        home = Path(tmp) / "Home.disk"
        home.write_bytes(build(payloads))
        opts["home"] = home
        with Guest(args.qemu, args.output.resolve(), "files-keyboard", **opts) as vm:
            vm.key("ctrl-k")
            vm.key("tab")
            vm.key("tab")
            vm.expect("files-scope", "Files   /   1 of 12", color=MUTED, font=2)
            vm.key("end")
            vm.expect("files-end", "Files   /   12 of 12", color=MUTED, font=2)
            vm.type_text("page09")
            vm.expect("files-narrow", "Files   /   1 of 1", color=MUTED, font=2)
            vm.key("ctrl-u")
            vm.key("tab")
            vm.expect("actions-scope", "Actions   /   1 of 5", color=MUTED, font=2)
            vm.expect("media-action", "Media library", color=INK, font=2)
            vm.expect("web-action", "Web pages", color=INK, font=2)
            vm.key("esc")
            vm.key("f2")
            vm.expect("keyboard-hint", "Arrows to select a file", color=MUTED, font=0)
            vm.key("ret")
            vm.expect("no-unfocused-open", "Documents", color=INK, font=4)
            vm.type_text("/")
            vm.type_text("missing")
            vm.key("ret")
            vm.expect("prefix-not-found", "Jump: missing", color=INK, font=0)
            vm.key("delete")
            vm.expect("delete-disabled-while-typing", "Jump: missing", color=INK, font=0)
            vm.key("esc")
            vm.key("ret")
            vm.expect("cancel-preserves-no-selection", "Documents", color=INK, font=4)
            vm.type_text("/")
            vm.type_text("PAGE11")
            vm.key("ret")
            vm.expect("prefix-found-on-last-page", "page11.txt", color=INK, font=1)
            vm.key("ctrl-r")
            vm.expect("rename-target", "page11.txt", color=INK, font=6)
            vm.line("last.txt")
            vm.wait_for("store: committed generation 2")
            vm.key("home")
            vm.key("delete")
            vm.expect("delete-target", "Delete this file?", color=INK, font=4)
            vm.expect("correct-delete-name", "page00.txt", color=MUTED, font=1)
            vm.key("esc")
            # Duplicate twice without replacing the first copy.
            for generation in (3, 4):
                vm.key("ctrl-d")
                vm.wait_for(f"store: committed generation {generation}")
            for generation in range(5, 13):
                vm.key("home")
                vm.key("delete")
                vm.key("ret")
                vm.wait_for(f"store: committed generation {generation}")
            for generation in range(13, 21):
                vm.key("ctrl-z")
                vm.wait_for(f"store: committed generation {generation}")
            vm.poweroff()
        saved, issues = inspect(home.read_bytes())
        expected = dict(payloads)
        expected["last.txt"] = expected.pop("page11.txt")
        expected["page00-1.txt"] = expected["page00.txt"]
        expected["page00-2.txt"] = expected["page00.txt"]
        assert not issues and saved.files == expected, "Wrong file changed on disk"
    print("PASS: Files focus, no implicit open, case-insensitive filename jump, last-page rename, cancel delete, duplicate twice and undo eight deletions")


if __name__ == "__main__":
    main()
