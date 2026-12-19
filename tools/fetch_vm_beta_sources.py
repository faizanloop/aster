#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Recover and verify the public source inputs for the Aster VM beta."""
import argparse
import hashlib
from pathlib import Path
import shutil
import subprocess
import tarfile
from tempfile import TemporaryDirectory

ROOT=Path(__file__).resolve().parents[1]
BASE={
    "monocypher":("https://codeload.github.com/LoupVaillant/Monocypher/tar.gz/refs/tags/4.0.2",
                  "bc1ca30b1b2654e4e7daf2492c0d204200e55137f23fda6b7142fd7d523bd6b4"),
    "micropython":("https://codeload.github.com/micropython/micropython/tar.gz/refs/tags/v1.25.0",
                   "b9fa8ca6725332efbc4b796696c9a794460304c6535bbc5cca809c818befc886"),
}
PORTS={
    "Python-3.13.18.tar.xz":"https://www.python.org/ftp/python/3.13.18/Python-3.13.18.tar.xz",
    "bzip2_1.0.8.orig.tar.gz":"https://sourceware.org/pub/bzip2/bzip2-1.0.8.tar.gz",
    "musl.tar.gz":"https://deb.debian.org/debian/pool/main/m/musl/musl_1.2.6.orig.tar.gz",
    "openssl_3.5.10.orig.tar.gz":"https://www.openssl.org/source/openssl-3.5.10.tar.gz",
    "sqlite-amalgamation-3550000.zip":"https://www.sqlite.org/2026/sqlite-amalgamation-3550000.zip",
    "xz-utils_5.8.5.orig.tar.xz":"https://deb.debian.org/debian/pool/main/x/xz-utils/xz-utils_5.8.5.orig.tar.xz",
    "zlib.tar.gz":"https://github.com/madler/zlib/releases/download/v1.3.2/zlib-1.3.2.tar.gz",
    "quickjs.tar.xz":"https://bellard.org/quickjs/quickjs-2026-06-04.tar.xz",
}
TINY="tcc-3d75aa81765c1231b00a54249e3febb3619f0fb0.tar.gz"
PORTS[TINY]="https://codeload.github.com/TinyCC/tinycc/tar.gz/3d75aa81765c1231b00a54249e3febb3619f0fb0"

def verified(path, url, expected):
    def digest(p):
        with p.open("rb") as f:
            return hashlib.file_digest(f,"sha256").hexdigest()
    path.parent.mkdir(parents=True,exist_ok=True)
    if path.is_symlink():
        raise ValueError(f"Refusing a symbolic link: {path}")
    if path.exists():
        if digest(path)!=expected:
            raise ValueError(f"Existing file has a different checksum: {path}")
        return
    with TemporaryDirectory(prefix=".aster-source-",dir=path.parent) as tmp:
        pending=Path(tmp)/"download"
        subprocess.run(["curl","--fail","--location","--silent","--show-error","--max-time","180",url,"-o",str(pending)],check=True)
        if digest(pending)!=expected:
            raise ValueError(f"Checksum mismatch: {url}")
        # Exclusive publication avoids replacing an existing file on a race.
        with path.open("xb") as out,pending.open("rb") as src:
            shutil.copyfileobj(src,out)

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--ports",action="store_true",help="also retrieve CPython, QuickJS and TinyCC source")
    args=p.parse_args()
    vendor=ROOT/"vendor"
    for name,(url,digest) in BASE.items():
        archive=vendor/"cache"/(name+".tar.gz")
        verified(archive,url,digest)
        target=vendor/name
        if target.exists():
            print(f"Preserved existing source tree: {name}; use a clean tree for exact reproduction")
            continue
        with TemporaryDirectory(prefix=".aster-unpack-",dir=vendor) as tmp:
            d=Path(tmp)
            with tarfile.open(archive) as tar:
                tar.extractall(d,filter="data")
            folders=list(d.iterdir())
            if len(folders)!=1 or not folders[0].is_dir():
                raise ValueError(f"Expected one source folder in {archive}")
            folders[0].rename(target)
        print(f"Verified and extracted {name}")
    if args.ports:
        hashes={Path(n).name:sha for sha,n in (line.split() for line in (ROOT/"ports/SHA256SUMS").read_text().splitlines())}
        hashes[TINY]="06acd940a72fae3a1e36becdda72b150e0796fe8c1f80396f0807168376ff5e2"
        for name,url in PORTS.items():
            verified(vendor/"ports"/name,url,hashes[name])
            print(f"Verified {name}")

if __name__=="__main__":
    main()
