#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Create a versioned Aster read-only application volume. No kernel relink."""
import argparse
import hashlib
import struct
import tempfile
from pathlib import Path

HEADER = struct.Struct("<8sIIIIQ32s")
INDEX = struct.Struct("<144sQQ32s")
MAGIC = b"ASTERPK1"
MAX_FILES = 16384
MAX_BYTES = 512 * 1024 * 1024


def build(files, dest):
    if not 1 <= len(files) <= MAX_FILES:
        raise ValueError("unsupported number of entries")
    entries = bytearray()
    if dest.is_symlink() or (dest.exists() and not dest.is_file()):
        raise ValueError("output must be a regular file")
    dest.parent.mkdir(exist_ok=True, parents=True)
    with tempfile.TemporaryDirectory(dir=dest.parent) as tmp:
        out = Path(tmp) / "out"
        with out.open("w+b") as stream:
            stream.seek(HEADER.size + INDEX.size * len(files))
            for key, src in sorted(files.items()):
                name = key.encode("ascii")
                if not (1 < len(name) < 144 and key[0] == "/" and all(
                        32 <= c < 127 for c in name) and
                        not set(key[1:].split("/")) & {"", ".", ".."}):
                    raise ValueError(f"bad path {key!r}")
                if src.is_symlink() or not src.is_file():
                    raise ValueError(f"expected a regular file at {src}")
                data = src.read_bytes()
                # Large immutable files can back process pages without a copy.
                align = 4096 if len(data) >= 65536 else 16
                pos = (stream.tell() + align - 1) & -align
                if pos + len(data) > MAX_BYTES:
                    raise ValueError("volume too large")
                entries += INDEX.pack(name, pos, len(data), hashlib.sha256(data).digest())
                stream.seek(pos)
                stream.write(data)
            total = (stream.tell() + 511) & -512
            stream.truncate(total)
            stream.seek(0)
            stream.write(HEADER.pack(MAGIC, 1, HEADER.size, len(files), INDEX.size, total,
                                     hashlib.sha256(entries).digest()))
            stream.write(entries)
        out.replace(dest)
    print(f"{dest.name}  {len(files)} files, {total} bytes")


def collect(folder):
    if not folder.is_dir():
        raise ValueError(f"missing directory {folder}")
    return {"/" + src.relative_to(folder).as_posix(): src
            for src in folder.rglob("*") if not src.is_dir()}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("dest", type=Path)
    parser.add_argument("--apps", type=Path, help="additional ELF files with Aster SDK entrypoints")
    parser.add_argument("--key", type=Path, help="trusted application public key")
    parser.add_argument("--owner", type=Path, help="additional trusted Ed25519 public key")
    parser.add_argument("--tools", type=Path, help="tool disk whose catalog to pin")
    parser.add_argument("--anchor", type=Path, help="32-byte tool catalog hash")
    opts = parser.parse_args()
    tree = collect(opts.folder)
    if opts.apps:
        for name, path in collect(opts.apps).items():
            if name.count("/") != 1 or len(name) > 24:
                raise ValueError(f"invalid application name: {name}")
            tree["/apps" + name] = path
    for name, path in [("apps.ed25519", opts.key), ("owner.ed25519", opts.owner),
                       ("tools.sha256", opts.anchor)]:
        if path:
            if path.stat().st_size != 32:
                raise ValueError(f"{name} requires exactly 32 bytes")
            tree["/trust/" + name] = path
    with tempfile.TemporaryDirectory() as folder:
        if opts.tools:
            with opts.tools.open("rb") as tool_file:
                magic, version, start, count, stride, size, digest = HEADER.unpack(tool_file.read(HEADER.size))
                if ((magic,version,start,stride)!=(MAGIC,1,HEADER.size,INDEX.size)
                        or not 0<count<=MAX_FILES or size != opts.tools.stat().st_size
                        or hashlib.sha256(tool_file.read(count*stride)).digest() != digest):
                    raise ValueError("damaged tool catalog")
            path = Path(folder) / "tools.sha256"
            path.write_bytes(digest)
            tree["/trust/tools.sha256"] = path
        build(tree, opts.dest)
