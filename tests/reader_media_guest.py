#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Check the native media player and web controls on a real Aster framebuffer.
All web responses use a private fixture unless --live-web is explicitly set.
"""
import argparse
from contextlib import nullcontext
from pathlib import Path
import struct
import sys
from tempfile import TemporaryDirectory
from time import sleep
from unittest.mock import patch

from guest import Guest, disk_args, firmware
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from tools import media, reader_lab, web_pages

INK = 0x1a2828
MUTED = 0x4e605b
PAGES = ["https://example.com/", "https://www.iana.org/help/example-domains"]


def library(path):
    # One unaligned still followed by multi-chunk video frames. This also
    # tests the guest independently of host codecs and the media encoder.
    data = bytearray(media.DATA)
    struct.pack_into("<8sI", data, 0, media.MAGIC, 2)
    for i, (name, w, h, fps, colors) in enumerate((
        (b"field.png", 37, 21, 0, [0x07e0]),
        (b"motion.mp4", 320, 180, 2, [0xf800] * 4 + [0x001f] * 4),
    )):
        media.ENTRY.pack_into(data, 512 + i * 64, name, w, h, len(colors), fps,
                              len(data), w * h * 2 * len(colors))
        for c in colors:
            data.extend(struct.pack("<H", c) * (w * h))
    data.extend(bytes(-len(data) % 512))
    path.write_bytes(data)
    media.validate(path)
    return data


def launch(vm, term):
    vm.key("f1")
    vm.type_text(term)
    vm.key("ret")


def check_player(v):
    launch(v, "media")
    v.expect("library", "Media library", font=2, color=INK, timeout=8)
    v.key("ret")
    v.expect("picture", "37 x 21", font=0, color=MUTED, timeout=5)
    assert v.data.count(bytes.fromhex("00ff00")) > 25000
    v.key("esc")
    v.key("down")
    v.key("ret")
    v.expect("motion", "Pause", font=2, color=0xffffff, timeout=5)
    v.key("spc")
    v.key("home")
    v.expect("paused", "1 / 8 frames", font=0, color=INK)
    assert v.data.count(bytes.fromhex("ff0000")) > 25000
    sleep(0.65)
    v.expect("still-paused", "1 / 8 frames", font=0, color=INK)
    v.key("right")
    v.expect("seek", "3 / 8 frames", font=0, color=INK)
    v.key("spc")
    v.expect("ended", "8 / 8 frames", font=0, color=INK, timeout=10)
    assert v.data.count(bytes.fromhex("0000ff")) > 25000
    v.expect("replay", "Play", font=2, color=0xffffff, timeout=4)
    v.key("esc")
    v.expect("back-to-list", "Media library", font=2, color=INK)
    v.key("h")


def check_pages(v, live):
    launch(v, "web")
    v.expect("catalog", "Web pages", font=4, color=INK, timeout=10)
    v.key("1")
    v.expect("page", "Example Domain" if live else "Guest web proof", font=4, color=INK, timeout=20)
    assert v.text_on_screen(PAGES[0], font=0, color=MUTED)
    if not live:
        v.key("end")
        v.expect("scrolled", "Last line of the document", font=1, color=INK, timeout=6)
        v.key("home")
        v.expect("first", "Guest web proof", font=4, color=INK)
    v.key("2")
    v.expect("other", "Example Domains" if live else "Another page", font=4, color=INK, timeout=20)
    assert v.text_on_screen(PAGES[1], font=0, color=MUTED)
    v.key("b")
    v.expect("back", "Example Domain" if live else "Guest web proof", font=4, color=INK, timeout=20)
    if not live:
        v.key("r")
        v.expect("reload", "Request 3", font=1, color=INK, timeout=20)
        v.key("2")
        v.expect("wrong-address", "Web pages unavailable.", font=1, color=INK, timeout=15)
        assert not v.text_on_screen("Wrong page", font=1, color=INK)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--qemu", default="qemu-system-x86_64")
    p.add_argument("--media", type=Path, required=True)
    p.add_argument("--output", type=Path, required=True)
    p.add_argument("--ovmf", type=Path)
    p.add_argument("--live-web", action="store_true", help="fetch the two public example pages")
    args = p.parse_args()
    out = args.output.resolve()
    out.mkdir(parents=True, exist_ok=False)
    opts = dict(iso=args.media.resolve() / "Aster12.iso", ram=192, boot_timeout=120)
    if args.ovmf:
        opts.update(firmware=firmware(args.ovmf.resolve()), img=args.media.resolve() / "Aster12-UEFI.img")

    original = web_pages.WebPages.lookup
    seen = []

    def lookup(pages, path):
        seen.append(path)
        if path == "/web":
            return original(pages, path)
        if path == "/web/1":
            text = (PAGES[0] + "\n# Guest web proof\nRequest " + str(seen.count(path)) +
                    "\n[2] Another page\n" + "Long paragraph in the web document. " * 300 +
                    "\nLast line of the document")
            return text.encode("ascii")
        if path == "/web/2":
            if seen.count(path) > 1:
                return b"https://different.example/\nWrong page"
            return (PAGES[1] + "\n# Another page\n").encode("ascii")
        return None

    scope = nullcontext() if args.live_web else patch.object(web_pages.WebPages, "lookup", lookup)
    with TemporaryDirectory() as tmp:
        path = Path(tmp) / "test.disk"
        raw = library(path)
        disk = disk_args(path, "library", True)
        with scope, reader_lab.fixture(args.qemu, PAGES) as flags:
            with Guest(args.qemu, out, "reader", extra=disk + flags, **opts) as v:
                v.wait_for("virtio: read-only media library")
                check_player(v)
                check_pages(v, args.live_web)
                v.poweroff()
        if not args.live_web:
            assert seen == ["/web", "/web/1", "/web/2", "/web/1", "/web/1", "/web/2"], seen
        assert path.read_bytes() == raw
        # Bypass the launcher preflight. The guest must still reject a bad index.
        struct.pack_into("<I", raw, 512 + 56, 0xffffffff)
        path.write_bytes(raw)
        with Guest(args.qemu, out, "bad-library", extra=disk, **opts) as v:
            launch(v, "images")
            v.expect("rejected", "Unable to read this library", font=4, color=INK, timeout=8)
            v.key("w")
            v.expect("offline", "Offline. Launch with --web-page", font=1, color=INK)
            v.key("d")
            v.expect("recovered", "Aster Field Notes", font=4, color=0x19493d)
            v.poweroff()


if __name__ == "__main__":
    main()
