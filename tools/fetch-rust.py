#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Fetch only the optional guest Rust compiler and standard library."""
from hashlib import sha256
from pathlib import Path
from tempfile import TemporaryDirectory
from urllib.request import urlopen

root = Path(__file__).resolve().parents[1]
for line in (root / 'ports/TOOL-SHA256SUMS').read_text().splitlines():
    digest, name = line.split()
    dest = root / name
    if not dest.name.endswith('-x86_64-unknown-linux-musl.tar.xz'):
        continue
    if dest.exists():
        if sha256(dest.read_bytes()).hexdigest() != digest:
            raise SystemExit(f'Unexpected existing file {dest}. Preserved unchanged.')
    else:
        with TemporaryDirectory(dir=dest.parent) as tmp:
            path = Path(tmp) / dest.name
            h = sha256()
            with urlopen('https://static.rust-lang.org/dist/' + dest.name, timeout=120) as src, path.open('xb') as out:
                while chunk := src.read(1048576):
                    h.update(chunk)
                    out.write(chunk)
            if h.hexdigest() != digest:
                raise SystemExit('Unexpected SHA-256 for ' + name)
            path.replace(dest)
    print('Verified', name)
