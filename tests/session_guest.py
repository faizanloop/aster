#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Test the guest's RAM-only lock through real keyboard input and framebuffer."""
import argparse
from pathlib import Path
import sys
import tempfile
import time

from guest import Guest, firmware
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"tools"))
from home import build, inspect

WHITE=0xecf3ee
AMBER=0xf9c99e
# Synthetic, public test strings only. Never use or log a real passphrase.
PASS="demo-guest-only"
WRONG="wrong-guest-key"


def exercise(v, mode):
    v.key("f4")
    v.line("cat kept.txt")
    v.expect(mode+"-home-before","saved before lock",timeout=8)
    v.key("f8")
    v.expect(mode+"-enroll","Set a session passphrase",font=4,color=WHITE,timeout=8)
    v.type_text(PASS)
    v.expect(mode+"-masked","********",font=6,color=WHITE,timeout=8)
    assert not v.text_on_screen(PASS,font=6,color=WHITE)
    v.key("ret")
    v.expect(mode+"-confirm","Confirm passphrase",font=4,color=WHITE,timeout=8)
    if mode=="bios":
        v.line(WRONG)
        v.expect(mode+"-mismatch","Passphrases did not match.",font=0,color=AMBER,timeout=12)
        v.line(PASS)
    v.line(PASS)
    v.wait_for("session: locked",timeout=25)
    v.expect(mode+"-locked","Session locked",font=4,color=WHITE,timeout=10)
    v.key("f4");v.key("f12");v.key("esc")
    v.expect(mode+"-hotkeys-blocked","Session locked",font=4,color=WHITE,timeout=8)
    assert not v.text_on_screen("saved before lock")
    v.line(WRONG)
    v.wait_for("session: unlock rejected",timeout=25)
    v.expect(mode+"-wrong","Passphrase not accepted.",font=0,color=AMBER,timeout=8)
    v.key("ret",0.08)
    v.expect(mode+"-throttled","Wait before trying again.",font=0,color=AMBER,timeout=8)
    time.sleep(3)
    v.line(PASS)
    v.wait_for("session: unlocked",timeout=25)
    v.expect(mode+"-home-restored","saved before lock",timeout=8)
    v.key("f8")
    v.wait_for("session: locked",count=2,timeout=15)
    v.expect(mode+"-relock","Session locked",font=4,color=WHITE,timeout=8)
    v.line(PASS)
    v.wait_for("session: unlocked",count=2,timeout=25)
    v.poweroff()


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--media",type=Path,required=True)
    p.add_argument("--output",type=Path,required=True)
    p.add_argument("--ovmf",type=Path,required=True)
    p.add_argument("--qemu",default="qemu-system-x86_64")
    a=p.parse_args()
    a.output.mkdir(parents=True,exist_ok=False)
    m=a.media.resolve()
    with tempfile.TemporaryDirectory() as d:
        home=Path(d)/"Home.disk"
        home.write_bytes(build({"kept.txt":b"saved before lock"}))
        for mode in ("bios","uefi"):
            args={} if mode=="bios" else dict(firmware=firmware(a.ovmf.resolve()),img=m/"Aster12-UEFI.img")
            with Guest(a.qemu,a.output.resolve(),"lock-"+mode,iso=m/"Aster12.iso",home=home,ram=256,boot_timeout=120,**args) as v:
                exercise(v,mode)
        with Guest(a.qemu,a.output.resolve(),"lock-no-rng",iso=m/"Aster12.iso",home=home,
                   ram=256,rng=False,cpu="qemu64,-rdrand",boot_timeout=120) as v:
            v.wait_for("security: no entropy device")
            v.key("f8");v.line(PASS);v.line(PASS)
            v.expect("refused-no-entropy","No secure random source. Lock not armed.",font=0,color=AMBER,timeout=8)
            assert "session: locked" not in v.log.read_text()
            v.key("esc");v.poweroff()
        saved,warnings=inspect(home.read_bytes())
        assert not warnings and saved.files=={"kept.txt":b"saved before lock"}
    print("PASS: both firmware modes enrolled, masked, checked retry delay, blocked hotkeys, unlocked, relocked and preserved Home. Missing entropy failed closed.")


if __name__=="__main__":
    main()
