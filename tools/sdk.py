#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Build a freestanding Aster ELF independently of the kernel build."""
from pathlib import Path
import argparse
import os
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def build(source, destination):
    source = Path(source).resolve()
    destination = Path(destination)
    options = ["-m64", "-O2", "-Wall", "-Wextra", "-ffreestanding", "-fno-stack-protector",
               "-fno-pie", "-fno-asynchronous-unwind-tables", "-fno-strict-aliasing",
               "-mno-red-zone", "-fcf-protection=none", "-I" + str(ROOT / "include"),
               "-I" + str(ROOT / "sdk"), "-fdata-sections", "-ffunction-sections"]

    def run(args):
        subprocess.run([str(a) for a in args], check=True)

    if destination.is_symlink() or (destination.exists() and not destination.is_file()):
        raise ValueError("expected a regular output file")
    if destination.resolve() == source:
        raise ValueError("choose a distinct output file")
    destination.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=destination.parent) as tmp:
        area = Path(tmp)
        cc = os.environ.get("CC", "gcc")
        for name, path in (("common", "include/common.c"), ("stub", "user/native.c")):
            run([cc, "-std=gnu11", *options, "-c", ROOT / path, "-o", area / (name + ".o")])
        if source.suffix == ".rs":
            run([os.environ.get("RUSTC", "rustc"), "--edition=2021", "--crate-type=lib",
                 "--emit=obj", "-Cpanic=abort", "-Cno-redzone=yes", "-Crelocation-model=static",
                 "-Copt-level=s", source, "-o", area / "app.o"])
        elif source.suffix in (".cpp", ".cc", ".cxx"):
            run([os.environ.get("CXX", "g++"), "-std=c++20", *options, "-fno-exceptions", "-fno-rtti",
                 "-fno-threadsafe-statics", "-c", source, "-o", area / "app.o"])
        elif source.suffix == ".c":
            run([cc, "-std=gnu11", *options, "-c", source, "-o", area / "app.o"])
        else:
            raise ValueError("expected .c, .cpp, .cc, .cxx or .rs")
        run([os.environ.get("LD", "ld"), "-nostdlib", "-z", "max-page-size=4096",
             "-z", "noexecstack", "-s", "--gc-sections", "-T", ROOT / "user/user.ld",
             area / "app.o", area / "stub.o", area / "common.o", "-o", area / "app.elf"])
        (area / "app.elf").replace(destination)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("destination", type=Path)
    args = parser.parse_args()
    build(args.source, args.destination)
