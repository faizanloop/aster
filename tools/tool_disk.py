#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Package native C, C++ and Rust compilers for the optional read-only drive."""
import argparse
import tempfile
from pathlib import Path
import pack


def inputs(gnu, rust):
    target = "x86_64-linux-musl"
    gcc = Path("gcc") / target / "14.3.0"
    support = gnu / "lib" / gcc
    files = {
        "/bin/cxx": gnu / "libexec" / gcc / "cc1plus",
        "/bin/cc1": gnu / "libexec" / gcc / "cc1",
        "/bin/as": gnu / "bin/as",
        "/bin/ld": gnu / "bin/ld",
        "/usr/lib/libstdc++.a": gnu / "lib/libstdc++.a",
    }
    for obj in ("crtbeginS.o", "crtendS.o", "libgcc.a"):
        files["/usr/lib/" + obj] = support / obj
    for folder, prefix in ((support / "include", "/gcc"), (gnu / "include/c++/14.3.0", "/cxx")):
        for name, src in pack.collect(folder).items():
            files[prefix + name] = src
    if rust:
        files["/bin/musl"] = rust / "musl"
        files["/rust/bin/rustc"] = rust / "bin/rustc"
        files["/usr/lib/libstdlib.a"] = rust / "libstdlib.a"
        for pattern in ("lib/*.so*", "lib/rustlib/x86_64-unknown-linux-musl/lib/*.rmeta"):
            for path in rust.glob(pattern):
                files["/rust/" + path.relative_to(rust).as_posix()] = path
    return files


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--gnu", type=Path, default="build/toolchain/gnu/output-x86_64-linux-musl")
    p.add_argument("--rust", type=Path, default="build/toolchain/rust")
    p.add_argument("--no-rust", action="store_true")
    p.add_argument("--out", type=Path, default="media/Tools.disk")
    p.add_argument("--anchor", type=Path, help="save the digest of the newly built catalog")
    args = p.parse_args()
    pack.build(inputs(args.gnu, None if args.no_rust else args.rust), args.out)
    if args.anchor:
        with args.out.open("rb") as f:
            digest = pack.HEADER.unpack(f.read(pack.HEADER.size))[-1]
        args.anchor.parent.mkdir(parents=True, exist_ok=True)
        if args.anchor.is_symlink() or (args.anchor.exists() and not args.anchor.is_file()):
            p.error("expected a regular file for the catalog digest")
        with tempfile.TemporaryDirectory(dir=args.anchor.parent) as tmp:
            entry = Path(tmp)/"sha256"
            entry.write_bytes(digest)
            entry.replace(args.anchor)
