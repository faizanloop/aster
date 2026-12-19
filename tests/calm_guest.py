# SPDX-License-Identifier: GPL-2.0-only
"""Boot the Calm Python Edition and verify real BIOS guest program output."""
import argparse
from pathlib import Path
from guest import Guest

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--qemu",default="qemu-system-x86_64")
    p.add_argument("--iso",type=Path,default=Path("media/Aster12-Calm-Python-Edition.iso"))
    p.add_argument("--output",type=Path,required=True)
    args=p.parse_args()
    args.output.mkdir(parents=True,exist_ok=True)
    with Guest(args.qemu,args.output.resolve(),"aster-calm",iso=args.iso.resolve(),rng=True) as vm:
        boot=vm.log.read_text()
        assert "ELF Desktop ready in ring 3" in boot
        assert "PASS: kernel and user page permissions" in boot
        assert "no entropy device" not in boot
        vm.save("01-desktop")
        vm.key("f4")
        vm.run("py print(128*64)","8192","02-python-8192",timeout=15)
        vm.run("py print(17*19)","323","03-python-323",timeout=15)
        vm.key("ctrl-shift-n")
        vm.save("04-editor")
        before=vm.log.read_text().count("script: exit status ")
        vm.key("ctrl-ret")
        vm.done(before,timeout=20)
        vm.expect("05-editor-micropython","squared = 25",timeout=10)
        vm.key("f4")
        vm.run("app c Aster","Hello, Aster! From C.","06-c-sdk",timeout=15)
        vm.run("app cpp 5","C++ sum of squares = 55","07-cpp-sdk",timeout=15)
        vm.run("app rust 15","Rust Fibonacci = 610","08-rust-sdk",timeout=15)
        vm.run("app rust 9","Rust Fibonacci = 34","09-rust-sdk-rerun",timeout=15)
        vm.key("f7")
        vm.save("10-appearance")
        print("PASS: BIOS guest; MicroPython shell and editor; native C, C++ and Rust SDK apps.",flush=True)

if __name__=="__main__":
    main()
