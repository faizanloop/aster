# SPDX-License-Identifier: GPL-2.0-only
"""Guest language, memory, I/O, and isolation checks with ordinary user files."""
import argparse
from pathlib import Path
import sys
from tempfile import TemporaryDirectory

from guest import Guest, firmware
from smoke import ROOT, MEDIA, checks, check

sys.path.insert(0, str(ROOT / "tools"))
import home


def interactive(v):
    v.line('python n=int(input("Width? "));m=int(input("Height? "));print("area",n*m)')
    v.wait_for("runtime: waiting for line input", 1, 12)
    v.expect("width", "Width?")
    v.line("23")
    v.wait_for("runtime: waiting for line input", 2, 12)
    v.line("17")
    v.done(0)
    v.expect("area", "area 391")
    v.line('cc extern int scanf(const char*,...); extern int printf(const char*,...); '
           'int main(){int x;scanf("%d",&x);printf("x*x = %d",x*x);return 0;}')
    v.wait_for("runtime: waiting for line input", 3, 12)
    v.line("43")
    v.done(1)
    v.expect("scanf", "x*x = 1849")
    v.line('python import sys;print("count",len(sys.stdin.read()))')
    v.wait_for("runtime: waiting for line input", 4, 12)
    v.key("ctrl-d")
    v.done(2)
    v.expect("eof", "count 0")
    v.line('python print(input("Please enter a value"))')
    v.wait_for("runtime: waiting for line input", 5, 12)
    v.key("ctrl-c")
    v.done(3, 4)
    v.expect("cancel-input", "Stopped by user.")
    v.run('js console.log("recovered", 921*9)', "recovered 8289", "after-input-cancel")


def execution(vm):
    vm.run("run vm.c", "resize verified 210", "vm-c")
    vm.run("run priv.c", "checked 5 invalid spans", "priv-c")
    vm.run('cc int main(void){__asm__("ud2");return 0;}',
           "Program stopped (invalid instruction)", "trap", 3)
    vm.run('js console.log("after traps",Math.trunc(Math.sqrt(741321)))',
           "after traps 861", "after-traps")


def execution_on(qemu, out, tmp, media):
    programs = ROOT / "tests/programs"
    initial = home.build({name: (programs / name).read_bytes() for name in ("vm.c", "priv.c")})
    disk = tmp / "Execution.disk"
    disk.write_bytes(initial)
    with Guest(qemu, out, "execution", ram=256, cpu="max", home=disk,
               iso=media / "Aster12.iso", boot_timeout=120) as vm:
        vm.key("f4")
        execution(vm)
        vm.poweroff()
    check(disk.read_bytes() == initial, "Memory checks and recovery left Home unchanged")


def cases(qemu, ovmf, out, tmp, tools):
    programs = {p.name:p.read_bytes() for p in sorted((ROOT / "tests/programs").iterdir())
                if p.is_file() and p.suffix in (".py", ".c", ".cpp", ".java", ".rs", ".js")}
    initial = home.build(programs)
    disk = tmp / "Runtime.disk"
    disk.write_bytes(initial)
    with Guest(qemu, out, "runtime", ram=256, cpu="max", home=disk) as vm:
        vm.wait_for("security: SMEP enabled")
        vm.wait_for("security: SMAP enabled")
        vm.wait_for("security: entropy source available")
        check(True, "CPU supports and Aster enabled SMEP, SMAP and an entropy source")
        vm.key("f4")
        interactive(vm)
        for file, expected in [
            ("files.py", "scratch 157661 33554432"),
            ("stdlib.py", "pool 22381 buffer 10983960"),
            ("database.py", "decompressed 2048 bytes"),
            ("events.py", "async squares 620"),
            ("denied.py", "denied 8 before"),
        ]:
            vm.run("run " + file, expected, file.replace(".", "-"))
        vm.run('python print("text"*5000)', "[output truncated]", "oversize-output")
        vm.run('c int main(void){ for(;;){} }', "Time limit reached", "busy-loop", 2, 50)
        execution(vm)
        vm.run('python print(52 / 0)', "ZeroDivisionError", "py-exception", 1)
        vm.run('js throw new TypeError("Bad input")', "TypeError: Bad input", "js-exception", 1)
        vm.run('cc int main(){return 27;}', "Exit status 27", "nonzero", 1)
        vm.run('py3 import sys;print("system",sys.platform,sys.version_info.minor)',
               "system aster 13", "python-platform")
        vm.poweroff()
    check(disk.read_bytes() == initial, "Guest programs and failures left the Home disk unchanged")
    with Guest(qemu, out, "old-cpu", cpu="Conroe", ram=64, rng=False) as vm:
        vm.wait_for("secure random requests unavailable")
        vm.key("f4")
        vm.run('python print("power",17**8)', "power 6975757441", "python64")
        vm.run('js console.log("sum",[31,47,54].reduce((a,b)=>a+b,0))', "sum 132", "js64")
        vm.run('py3 import os;print(os.urandom(8))', "Error", "no-entropy", 1)
        vm.run('py3 x=bytearray(100000000)', "MemoryError", "low-memory", 1)
        vm.run('python print("alive",len(set("apartment")))', "alive 7", "after-oom")
        vm.run('cc extern int puts(const char*);int main(){puts("a tiny program");return 0;}',
               "a tiny program", "c64")
        vm.poweroff()
    if not tools:
        return
    with Guest(qemu, out, "language-tools", firmware=firmware(ovmf), ram=1024, cpu="max",
               home=disk, tools=tools) as v:
        v.wait_for("security: SMAP enabled")
        v.key("f4")
        v.run("run sample.java", "sorted [4, 9, 16, 25, 36, 49, 64]", "collections")
        v.run("run error.java", "IllegalStateException: bad", "java-throw", 1)
        v.run("run bad.java", "Unexpected token", "java-syntax", 1)
        v.run("run normal.cpp", "Caught wrong 1", "cpp-throw")
        v.run("run thread.rs", "sum 225", "rust-thread")
        v.run('gcc int main(void){return doesnotexist();}', "error:", "gcc-invalid", 1)
        v.run('rs fn main(){let n: i32 = "hello";println!("{}",n);}', "mismatched types",
              "rust-types", 1)
        v.run('rs fn main(){let n = ;}', 'expected expression', 'rust-parse', 1)
        v.run('rs fn main(){let a=Box::new(8);let _b=a;drop(a);}', 'moved here',
              'rust-ownership', 1)
        v.run('rs fn main(){println!("power {}",13u64.pow(4));}', 'power 28561',
              'rust-after-errors')
        check("user trap" not in v.log.read_text(), "Compiler errors caused no runtime traps")
        v.run('cpp int main(){int n = ;return n;}', "error:", "cpp-invalid", 1)
        v.run('js console.log("twice",49+49)', "twice 98", "post-compiler-error")
        v.poweroff()
    check(disk.read_bytes() == initial, "Toolchain jobs left all application sources intact")


if __name__=="__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--qemu", default="qemu-system-x86_64")
    parser.add_argument("--ovmf", type=Path, default=Path("/usr/share/OVMF"))
    parser.add_argument("--tools", type=Path, default=MEDIA/"Tools.disk")
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--core", action="store_true", help="skip jobs that require Tools.disk")
    mode.add_argument("--execution-on", type=Path, metavar="MEDIA",
                      help="run only the memory and fault checks on a Studio or Developer media directory")
    parser.add_argument("--evidence", type=Path)
    a = parser.parse_args()
    with TemporaryDirectory() as tmp:
        out = (a.evidence or Path(tmp)).resolve()
        out.mkdir(parents=True, exist_ok=True)
        if a.execution_on:
            execution_on(a.qemu, out, Path(tmp), a.execution_on)
        else:
            cases(a.qemu, a.ovmf, out, Path(tmp), None if a.core else a.tools)
    print(len(checks), "checks passed")
