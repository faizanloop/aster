# SPDX-License-Identifier: GPL-2.0-only
"""Build native ELF programs in the guest. Boot without compilers or source."""
import argparse
from pathlib import Path
import sys
from tempfile import TemporaryDirectory
from guest import Guest, firmware, disk_args, INK
from smoke import ROOT, MEDIA, check, checks

sys.path.insert(0,str(ROOT/"tools"))
import builds
import home


def test(qemu,ovmf,out,tmp,tools):
    sources=tmp/"Home.disk"
    target=tmp/"Builds.disk"
    compiled=tmp/"Copy.disk"
    src=home.build({
        "first.c": b'#include <stdio.h>\n#include <stdlib.h>\nint main(int c,char** v){int n=c>1?atoi(v[1]):0;printf("square %d\\n",n*n);return 0;}',
        "two.cpp":b'#include <cstdio>\nint main(){int n=17;printf("new %d",n*103);}',
        "third.rs":b'fn main(){let n:u64=std::env::args().nth(1).unwrap().parse().unwrap();println!("Rust produced {}",n*(n+1)/2);}',
        "bad.c":b'int main(void){broken; return 1;}'
    })
    sources.write_bytes(src)
    builds.create(target)
    blank=target.read_bytes()
    check(blank==(MEDIA/"EmptyBuilds.disk").read_bytes(),"Empty Builds template matches the documented format")

    def dev(path):
        return disk_args(path,"builds",False)

    with Guest(qemu,out,"compile",home=sources,ram=1024,tools=tools,
               extra=dev(target)+disk_args(MEDIA/"Programs.disk","programs",True)) as vm:
        vm.wait_for("builds: mounted generation 0")
        vm.wait_for("verified Ed25519 catalog, entries 4")
        vm.key("f4")
        vm.run("build product first.c","Built product","build-c")
        vm.wait_for("builds: committed generation 1")
        initial=target.read_bytes()
        check("ELF /tmp/program" not in vm.log.read_text(),"Building did not run the new program")
        vm.run("start product 76","square 5776","built-c")
        vm.run("build product first.c","already exists","build-exists",1)
        vm.run("rebuild product bad.c","Exit status","bad-rebuild",1)
        check(initial==target.read_bytes(),"Name collision and compiler error left the entire build volume unchanged")
        vm.run("start product 39","square 1521","prior-build-still-works")
        vm.run("rebuild product two.cpp","Rebuilt product","replace-cpp")
        vm.run("build tri third.rs","Built tri","build-rust")
        vm.line("builds")
        vm.expect("build-list","2 local programs")
        vm.poweroff()
    image=target.read_bytes()
    check(sources.read_bytes()==src,"Building preserved all source files")
    with target.open("rb") as f:
        serial,items,warnings=builds.inspect(f)
        check(serial==3 and len(items)==2 and not warnings,"Three committed generations with two live programs")
        for name in ("tri","product"):
            data=builds.read(f,items[name])
            check(data[:7]==b"\x7fELF\x02\x01\x01" and data[18:20]==b"\x3e\0", f"{name} is a checksummed x86-64 ELF")
    with Guest(qemu,out,"standalone",firmware=firmware(ovmf),ram=192,extra=dev(target)) as vm:
        log=vm.wait_for("builds: mounted generation 3")
        check("checked read-only tools" not in log and "Home candidate" not in log,
              "Booted UEFI without Tools, Home or an application disk")
        vm.key("f1")
        vm.type_text("product")
        vm.save("local-search")
        vm.key("ret")
        vm.done(0)
        vm.expect("start-from-menu","new 1751")
        vm.run("start tri 705","Rust produced 248865","standalone-rust")
        vm.run("exec tri 123","Application not found","separate-names",1)
        check("/bin/musl" not in vm.log.read_text(),"Running compiled Rust did not invoke rustc")
        vm.line("remove-build tri")
        vm.wait_for("builds: committed generation 4")
        vm.run("start tri 7","Local program not found","removed",1)
        vm.poweroff()
    with Guest(qemu,out,"removed-again",ram=96,extra=dev(target)) as vm:
        vm.wait_for("builds: mounted generation 4")
        vm.key("f4")
        vm.run("start tri 32","Local program not found","removed-persisted",1)
        vm.run("start product","new 1751","preserved-program")
    bad=bytearray(image)
    bad[builds.offset(items["tri"].slot)+160]^=1
    compiled.write_bytes(bad)
    with Guest(qemu,out,"damaged-file",extra=dev(compiled)) as vm:
        vm.key("f4")
        vm.run("start tri 123","failed its checksum","modified-local-elf",1)
        vm.run("start product","new 1751","after-local-rejection")
    check(compiled.read_bytes()==bad,"Damaged program was never repaired or executed automatically")
    damaged=bytearray(image)
    damaged[16*512+504]^=1
    compiled.write_bytes(damaged)
    with Guest(qemu,out,"torn-build",extra=dev(compiled)) as vm:
        vm.wait_for("builds: rolled back")
        vm.wait_for("builds: mounted generation 2")
        vm.key("f4")
        vm.run("start product","new 1751","recovered-build-index")
    wrong=bytearray(blank)
    wrong[:6]=b"USER01"
    compiled.write_bytes(wrong)
    with Guest(qemu,out,"unlabelled",extra=dev(compiled),home=sources) as vm:
        vm.wait_for("ignoring unlabelled Builds")
        vm.key("f4")
        vm.run("build no first.c","writable labelled Builds disk","unlabelled-refused",1)
    check(compiled.read_bytes()==wrong,"An unlabelled 64 MiB disk was not modified")
    compiled.write_bytes(blank)
    with Guest(qemu,out,"build-from-editor",home=sources,ram=128,extra=dev(compiled)) as vm:
        vm.key("ctrl-n")
        vm.key("ctrl-l")
        vm.type_text("c")
        vm.key("ret")
        vm.type_text('extern int printf(const char*,...);\nint main(){printf("fresh %d",83*29);return 0;}')
        vm.key("ctrl-shift-b")
        vm.expect("build-dialog","Build local program",color=INK,font=4)
        vm.line("freshcalc")
        vm.done(0)
        vm.expect("editor-build","Built freshcalc")
        vm.run("start freshcalc","fresh 2407","editor-built-program")
    check(sources.read_bytes()==src,"An unsaved editor build did not save its source to Home")


if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--qemu",default="qemu-system-x86_64")
    p.add_argument("--ovmf",type=Path,default=Path("/usr/share/OVMF"))
    p.add_argument("--tools",type=Path,default=MEDIA/"Tools.disk")
    p.add_argument("--evidence",type=Path)
    a=p.parse_args()
    with TemporaryDirectory() as tmp:
        out=(a.evidence or Path(tmp)).resolve()
        out.mkdir(parents=True,exist_ok=True)
        test(a.qemu,a.ovmf,out,Path(tmp),a.tools)
    print(len(checks),"checks passed")
