#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Exercise local HTML/CSS and persistent appearance on the native Aster desktop."""
import argparse
from pathlib import Path
import sys
import tempfile

from guest import Guest, firmware
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"tools"))
from home import build, inspect

SOURCE = (b'<style>body{background:#e6ede8;color:#304657;padding:32px}h1{color:#15453b}</style>'
          b'<h1>Native web proof</h1><p>Reader rendered this Home file.</p>'
          b'<p><a href="guide.html">Guide</a> <a href="absent.html">Missing</a></p>'
          b'<p><a href="https://example.test/outside.html">External address</a></p>'
          b'<script>DO NOT EXECUTE</script>')
GUIDE = b'<style>h1{color:#15453b}</style><h1>Local second page</h1><p>Linked within Aster Home.</p>'
EXPECTED = {"page.html": SOURCE, "guide.html": GUIDE, "note.txt": b"Not an HTML document."}


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--media",type=Path,required=True)
    p.add_argument("--output",type=Path,required=True)
    p.add_argument("--ovmf",type=Path,required=True)
    p.add_argument("--qemu",default="qemu-system-x86_64")
    args=p.parse_args()
    media=args.media.resolve()
    args.output.mkdir(parents=True,exist_ok=False)
    out=args.output.resolve()
    opts=dict(iso=media/"Aster12.iso",img=media/"Aster12-UEFI.img",ram=256,boot_timeout=120)
    with tempfile.TemporaryDirectory() as d:
        home=Path(d)/"Home.disk"
        home.write_bytes(build(EXPECTED))
        with Guest(args.qemu,out,"web-bios",home=home,**opts) as v:
            v.key("f1");v.type_text("reader");v.key("ret")
            v.key("d")
            v.expect("built-in-example","Aster Field Notes",color=0x19493d,font=4,timeout=8)
            v.key("o");v.line("missing.html")
            v.expect("missing-local-page","That HTML file was not found in Home.",color=0x4e605b,font=0,timeout=8)
            v.key("esc");v.key("o");v.line("page.html")
            v.expect("local-custom-heading","Native web proof",color=0x15453b,font=4,timeout=8)
            v.expect("local-custom-body","Reader rendered this Home file.",color=0x304657,font=1,timeout=8)
            v.save("local-css-final")
            assert bytes.fromhex("e6ede8") in v.data, "local document background was not drawn"
            assert not v.text_on_screen("DO NOT EXECUTE",color=0x304657,font=1)
            v.key("l")
            v.expect("local-link-list","Local links",color=0x1a2828,font=2,timeout=8)
            v.expect("first-local-link","1. guide.html",color=0x1a2828,font=2,timeout=8)
            assert not v.text_on_screen("outside.html",color=0x1a2828,font=2)
            v.key("2")
            v.expect("missing-link-preserves-page","That HTML file was not found in Home.",color=0x4e605b,font=0,timeout=8)
            v.key("1")
            v.expect("followed-local-link","Local second page",color=0x15453b,font=4,timeout=8)
            v.key("b")
            v.expect("back-to-first-page","Native web proof",color=0x15453b,font=4,timeout=8)
            v.key("r")
            v.expect("reloaded-local-page","Reader rendered this Home file.",color=0x304657,font=1,timeout=8)
            v.key("o")
            v.expect("picker-file-count","2 Home HTML files",color=0x4e605b,font=0,timeout=8)
            v.expect("picker-first-html","guide.html",color=0x1a2828,font=0,timeout=8)
            v.expect("picker-second-html","page.html",color=0x1a2828,font=0,timeout=8)
            assert not v.text_on_screen("note.txt",color=0x1a2828,font=0)
            v.key("esc")
            v.expect("picker-cancel-keeps-page","Native web proof",color=0x15453b,font=4,timeout=8)
            v.key("o");v.key("down");v.key("ret")
            v.expect("picker-arrow-opens-first-sorted","Local second page",color=0x15453b,font=4,timeout=8)
            v.key("b")
            v.expect("picker-back-restores-page","Native web proof",color=0x15453b,font=4,timeout=8)
            v.key("f7")
            initial=v.log.read_text().count("store: committed generation")
            v.key("c")
            v.expect("high-contrast-light", "Appearance", color=0x0c1713, font=4, timeout=8)
            v.expect("session-only-hint", "Contrast lasts for this session.", color=0x35423d, font=0, timeout=8)
            assert v.log.read_text().count("store: committed generation") == initial
            v.key("tab")
            v.expect("system-status-open", "System status", color=0x0c1713, font=4, timeout=8)
            v.key("d")
            v.expect("status-ignores-theme-keys", "System status", color=0x0c1713, font=4, timeout=8)
            v.key("tab")
            v.expect("back-to-appearance", "Appearance", color=0x0c1713, font=4, timeout=8)
            v.key("3");v.wait_for("store: committed generation",count=initial+1,timeout=8)
            v.key("d");v.wait_for("store: committed generation",count=initial+2,timeout=8)
            v.expect("high-contrast-dark", "Appearance", color=0xf4fff8, font=4, timeout=8)
            v.key("c")
            v.expect("standard-contrast-dark", "Appearance", color=0xebf1ed, font=4, timeout=8)
            assert v.log.read_text().count("store: committed generation") == initial + 2
            v.poweroff()
        saved,issues=inspect(home.read_bytes())
        assert not issues and (saved.scene,saved.dark)==(2,1) and saved.files==EXPECTED
        with Guest(args.qemu,out,"web-uefi",home=home,firmware=firmware(args.ovmf.resolve()),**opts) as v:
            v.save("theme-persisted")
            corner=(75*v.w+6)*3
            assert v.data[corner:corner+3]==bytes.fromhex("403932"),"matte palette did not persist"
            v.key("f1");v.type_text("reader");v.key("ret")
            v.key("o");v.key("end");v.key("ret")
            v.expect("picker-end-opens-last-sorted","Native web proof",color=0x15453b,font=4,timeout=8)
            v.key("f7")
            initial=v.log.read_text().count("store: committed generation")
            v.key("c")
            v.expect("high-contrast-uefi", "Appearance", color=0xf4fff8, font=4, timeout=8)
            v.key("0");v.wait_for("store: committed generation",count=initial+1,timeout=8)
            v.expect("appearance-reset", "Appearance", color=0x1a2828, font=4, timeout=8)
            v.poweroff()
        saved,issues=inspect(home.read_bytes())
        assert not issues and (saved.scene,saved.dark)==(0,0) and saved.files==EXPECTED
        print("PASS: native HTML/CSS, local links, keyboard HTML picker, cancel, Back and Reload. Appearance survived BIOS/UEFI; reset preserved Home files.")


if __name__=="__main__":
    main()
