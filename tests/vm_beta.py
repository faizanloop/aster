# SPDX-License-Identifier: GPL-2.0-only
"""Release gate: boot real BIOS and UEFI guests; persist and reread a safe test file."""
from pathlib import Path
from tempfile import TemporaryDirectory
import argparse
import shutil
import sys

from guest import Guest, disk_args, firmware
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from home import inspect

FILENAME = "beta-proof.txt"
MARK_A = "FROM-BIOS-2741"
MARK_B = "FROM-UEFI-8816"

def verify():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("--media",type=Path,default=Path("media/beta"))
    cli.add_argument("--output",type=Path,required=True)
    cli.add_argument("--ovmf",type=Path,required=True)
    cli.add_argument("--qemu",default="qemu-system-x86_64")
    cli.add_argument("--cpython",action="store_true")
    cli.add_argument("--dev",action="store_true")
    args=cli.parse_args()
    args.output.mkdir(parents=True,exist_ok=False)
    out=args.output.resolve()
    images=args.media.resolve()
    common=dict(iso=images/"Aster12.iso",ram=256,rng=True,boot_timeout=120)
    with TemporaryDirectory() as scratch:
        disk=Path(scratch)/"test-home.disk"
        shutil.copyfile(images/"Workspace.disk",disk)
        builds=Path(scratch)/"test-builds.disk"
        extra=()
        if args.dev:
            shutil.copyfile(images/"EmptyBuilds.disk",builds)
            extra=disk_args(builds,"builds",False)
        with Guest(args.qemu,out,"A-bios",home=disk,extra=extra,**common) as b:
            b.wait_for("PASS: kernel and user page permissions")
            b.wait_for("security: entropy source available")
            b.save("01-bios-desktop")
            b.key("f4")
            b.line("tools")
            b.expect("02-runtime-status","CPython: installed" if args.cpython else "CPython: not installed",timeout=5)
            b.run("py print(19*23)","437","03-micropython",timeout=20)
            if args.cpython:
                b.run("py3 print('text '*4000)","[output truncated]","03-output-bound",timeout=50)
                b.run("py3 print('Ready',7*13)","Ready 91","03-output-reset",timeout=50)
                b.run("py3 print('CPython '+__import__('sys').version.split()[0])","CPython 3.13.18","04-cpython",timeout=50)
                b.run("py3 print(__import__('math').isqrt(123456789))","11111","05-cpython-stdlib",timeout=50)
                b.run("py3 print(__import__('sys').platform)","aster","05-cpython-platform",timeout=50)
                b.key("ctrl-shift-n")
                count=b.log.read_text().count("script: exit status ")
                b.key("ctrl-ret")
                b.done(count,timeout=50)
                b.expect("05-cpython-in-editor","5 squared = 25",timeout=15)
                b.key("f4")
            if args.dev:
                b.run("js console.log([3,7,11].reduce((x,y)=>x+y,0))","21","06-javascript",timeout=30)
                b.run("react function App(){const [n]=React.useState(23);return <p>{n*n}</p>}",
                      "<p>529</p>","06-react-render",timeout=60)
                b.run("ts const n:number=12;console.log(n*n)","144","06-typescript",timeout=40)
                b.line('write meter.c extern int printf(const char*,...); int main(void){printf("Built C value %d",17*19);return 0;}')
                b.run("build meter meter.c","Built meter","06-compile-c",timeout=30)
                b.run("start meter","Built C value 323","06-run-c",timeout=30)
            b.run("app kit stats 24 12 36", "total 72", "07-kit-stats")
            b.run("app kit base 255", "binary 11111111", "07-kit-base")
            b.run("app kit words calm by default", "words 3", "07-kit-words")
            b.run("app kit gcd 84 30", "gcd 6", "07-kit-gcd")
            b.run("app kit stats 18446744073709551615 1", "stats needs up to", "07-kit-overflow", status=1)
            b.run("app c Faizan", "Hello, Faizan! From C.", "07-sdk-c")
            b.run("app cpp 5", "C++ sum of squares = 55", "07-sdk-cpp")
            b.run("app rust 15","Rust Fibonacci = 610","07-sdk-rust",timeout=15)
            old=b.log.read_text().count("store: committed generation ")
            b.line(f"write {FILENAME} {MARK_A}")
            b.wait_for("store: committed generation ",count=old+1,timeout=8)
            b.line(f"cat {FILENAME}")
            b.expect("08-written-in-bios",MARK_A,timeout=5)
            if args.cpython:
                # Only our synthetic editor draft is unsaved. Verify Aster
                # requires confirmation rather than discarding it silently.
                b.key("f12")
                b.key("s")
                b.expect("08-unsaved-draft-guard","Discard unsaved changes?",color=0x1a2828,font=4,timeout=8)
                b.key("ret")
                b.p.wait(20)
                assert b.p.returncode==0 and "Power off" in b.log.read_text()
                print("PASS: confirmed shutdown after warning for unsaved test draft",flush=True)
            else:
                b.poweroff()
        first,warnings=inspect(disk.read_bytes())
        assert not warnings and first.files[FILENAME]==MARK_A.encode(),(first,warnings)
        with Guest(args.qemu,out,"B-uefi",home=disk,img=images/"Aster12-UEFI.img",
                   firmware=firmware(args.ovmf.resolve()),extra=extra,**common) as e:
            e.wait_for("UEFI GOP")
            e.wait_for("store: mounted generation ")
            e.save("09-uefi-desktop")
            e.key("f4")
            e.line(f"cat {FILENAME}")
            e.expect("10-bios-file-in-uefi",MARK_A,timeout=5)
            if args.cpython:
                e.run("py3 print(__import__('math').isqrt(65536))","256","11-uefi-cpython",timeout=50)
            e.run("app kit gcd 84 30","gcd 6","11-uefi-workshop",timeout=15)
            if args.dev:
                e.run("js console.log(13*13)","169","11-uefi-quickjs",timeout=30)
                e.run("start meter","Built C value 323","11-built-app-after-reboot",timeout=30)
            e.line(f"append {FILENAME} {MARK_B}")
            e.wait_for("store: committed generation ",timeout=8)
            e.line(f"cat {FILENAME}")
            e.expect("12-uefi-file-update",MARK_B,timeout=5)
            e.poweroff()
        second,warnings=inspect(disk.read_bytes())
        assert not warnings and second.generation>first.generation,(second,warnings)
        saved=second.files[FILENAME]
        assert saved==MARK_A.encode()+b"\n"+MARK_B.encode(),repr(saved)
        with Guest(args.qemu,out,"C-bios-reboot",home=disk,**common) as b:
            b.key("f4")
            b.line(f"cat {FILENAME}")
            b.expect("13-after-uefi-to-bios",MARK_A,timeout=5)
            b.expect("14-saved-in-both-modes",MARK_B,timeout=5)
            b.poweroff()
        print(f"PASS: durable Home generations {first.generation} to {second.generation}: {saved!r}",flush=True)

if __name__=="__main__":
    verify()
