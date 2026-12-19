#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Create or update an owner-signed Aster application disk using OpenSSL 3.

Offline operations always create a new image. Guest code receives just the
selected executable, argument string and capabilities in its signed entry.
"""
from dataclasses import dataclass
from pathlib import Path
from tempfile import TemporaryDirectory
import argparse
import hashlib
import json
import os
import re
import stat
import struct
import subprocess

MAGIC = b"ASTAPP01"
HEADER = struct.Struct("<8sIIQ32s32s64s360x")
ENTRY = struct.Struct("<24s48s48s16sHHIQQ32s")
ED25519_DER = bytes.fromhex("302a300506032b6570032100")
LIMIT = 128
MAX_APP = 8 << 20
MAX_MANIFEST = 64 << 10
MAX_DISK = 128 << 20
ABI = {"native-v1": (1, 0), "native-v2": (2, 0), "window-v2": (2, 1), "hosted-v1": (3, 0)}
ABI_NAME = {kind: name for name, kind in ABI.items()}


@dataclass
class Program:
    name: str
    title: str
    summary: str
    version: str
    abi: str
    data: bytes

    def validate(self):
        if not re.fullmatch(r"[A-Za-z0-9_-][A-Za-z0-9_.-]{0,22}", self.name):
            raise ValueError(f"invalid program identifier {self.name!r}")
        for field, limit in ((self.title, 48), (self.summary, 48), (self.version, 16)):
            if not 0 < len(field) < limit or any(ord(c) < 32 or ord(c) > 126 for c in field):
                raise ValueError(f"invalid text or length in {field!r}")
        if self.abi not in ABI or not 64 <= len(self.data) <= MAX_APP:
            raise ValueError("invalid ABI or executable length")
        if self.data[:7] != b"\x7fELF\x02\x01\x01" or self.data[18:20] != b"\x3e\0":
            raise ValueError("expected little-endian x86-64 ELF")


def sha(data):
    return hashlib.sha256(data).digest()


def public_key(key):
    der = subprocess.check_output(["openssl", "pkey", "-in", key, "-pubout", "-outform", "DER"])
    if len(der) != len(ED25519_DER) + 32 or not der.startswith(ED25519_DER):
        raise ValueError("expected an Ed25519 key")
    return der[-32:]


def generate(key, pub):
    if pub.exists() or key.exists() or key == pub:
        raise ValueError("use fresh output paths")
    with os.fdopen(os.open(key, os.O_CREAT | os.O_WRONLY | os.O_EXCL, 0o600), "wb") as out:
        subprocess.run(["openssl", "genpkey", "-algorithm", "Ed25519"], check=True, stdout=out)
    with pub.open("xb") as out:
        out.write(public_key(key))


def sign(data, key):
    with TemporaryDirectory() as tmp:
        message = Path(tmp) / "message"
        message.write_bytes(data)
        return subprocess.check_output(["openssl", "pkeyutl", "-sign", "-rawin", "-inkey", key, "-in", message])


def verify(data, signature, pub):
    with TemporaryDirectory() as tmp:
        root = Path(tmp)
        (root / "pub").write_bytes(ED25519_DER + pub)
        (root / "message").write_bytes(data)
        (root / "sig").write_bytes(signature)
        result = subprocess.run(["openssl", "pkeyutl", "-verify", "-rawin", "-pubin",
                                 "-keyform", "DER", "-inkey", root / "pub",
                                 "-in", root / "message", "-sigfile", root / "sig"],
                                stdout=subprocess.DEVNULL)
        if result.returncode:
            raise ValueError("invalid application catalog signature")


def encode(programs, key):
    if len(programs) > LIMIT:
        raise ValueError("too many applications")
    index = bytearray()
    names = set()
    result = bytearray(HEADER.size + len(programs)*ENTRY.size)
    for app in sorted(programs, key=lambda item: item.name):
        app.validate()
        if app.name in names:
            raise ValueError("duplicate application")
        names.add(app.name)
        pos = (len(result) + 4095) & -4096
        if pos + len(app.data) > MAX_DISK:
            raise ValueError("application disk exceeds 128 MiB")
        result.extend(bytes(pos-len(result)))
        result.extend(app.data)
        index += ENTRY.pack(app.name.encode(), app.title.encode(), app.summary.encode(),
                            app.version.encode(), *ABI[app.abi], 0, pos, len(app.data), sha(app.data))
    result.extend(bytes(-len(result) % 512))
    result[512:512+len(index)] = index
    h = HEADER.pack(MAGIC, 1, len(programs), len(result), public_key(key), sha(index), bytes(64))
    signature = sign(h[:88], key)
    result[:512] = h[:88] + signature + h[152:]
    return result


def decode(data, trusted):
    if len(data) < HEADER.size or len(data) > MAX_DISK or len(data) % 512:
        raise ValueError("bad disk length")
    tag, schema, count, size, pub, checksum, signature = HEADER.unpack_from(data)
    if tag != MAGIC or schema != 1 or count > LIMIT or size != len(data) or any(data[152:512]):
        raise ValueError("bad disk header")
    if pub != trusted:
        raise ValueError("untrusted signer")
    verify(data[:88], signature, trusted)
    prev = HEADER.size + count*ENTRY.size
    index = data[HEADER.size:prev]
    if sha(index) != checksum:
        raise ValueError("catalog hash mismatch")
    apps = []
    for name, title, summary, v, abi, flags, reserved, offset, size, digest in ENTRY.iter_unpack(index):
        if reserved or offset % 4096 or offset < prev or offset+size > len(data):
            raise ValueError("invalid program bounds")
        if (abi, flags) not in ABI_NAME:
            raise ValueError("unsupported application ABI or capabilities")
        body = data[offset:offset+size]
        if sha(body) != digest:
            raise ValueError("program checksum mismatch")
        fields = []
        for field in (name, title, summary, v):
            if not field.endswith(b"\0"):
                raise ValueError("unterminated field")
            fields.append(field.rstrip(b"\0").decode("ascii"))
        app = Program(*fields, ABI_NAME[(abi, flags)], bytes(body))
        app.validate()
        if apps and app.name <= apps[-1].name:
            raise ValueError("invalid catalog order")
        apps.append(app)
        prev = offset + size
    return apps


def read_regular(path, limit, description):
    """Read one bounded regular file and validate the opened descriptor."""
    before = path.lstat()
    if not stat.S_ISREG(before.st_mode) or before.st_size > limit:
        raise ValueError(f"expected {description} within the size limit")
    flags = os.O_RDONLY | getattr(os, "O_BINARY", 0)
    flags |= getattr(os, "O_NOFOLLOW", 0) | getattr(os, "O_NONBLOCK", 0)
    with os.fdopen(os.open(path, flags), "rb") as stream:
        actual = os.fstat(stream.fileno())
        if (not stat.S_ISREG(actual.st_mode) or not os.path.samestat(before, actual)
                or actual.st_size > limit):
            raise ValueError(f"expected an unchanged {description} within the size limit")
        body = stream.read(limit + 1)
    if len(body) > limit:
        raise ValueError(f"{description} exceeds its size limit")
    return body


def read_app(path):
    opts = json.loads(read_regular(path, MAX_MANIFEST, "application manifest").decode("utf-8"))
    if not isinstance(opts, dict) or set(opts) != {"name", "title", "summary", "version", "abi", "file"}:
        raise ValueError("manifest must contain name, title, summary, version, abi and file")
    if not all(isinstance(v, str) for v in opts.values()):
        raise ValueError("manifest fields must be strings")
    filename = opts.pop("file")
    if not filename or filename in {".", ".."} or "/" in filename or "\\" in filename:
        raise ValueError("expected an ELF file beside the manifest")
    binary = path.parent / filename
    if binary.name != filename:
        raise ValueError("expected an ELF file beside the manifest")
    app = Program(**opts, data=read_regular(binary, MAX_APP, "application executable"))
    app.validate()
    return app


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    ops = parser.add_subparsers(dest="op", required=True)
    gen = ops.add_parser("keygen", help="generate an owner key pair in two new files")
    gen.add_argument("private", type=Path)
    gen.add_argument("public", type=Path)
    for op in ("create", "install", "update", "uninstall", "list"):
        sub = ops.add_parser(op)
        if op != "create":
            sub.add_argument("disk", type=Path)
        if op == "list":
            sub.add_argument("--public", type=Path, required=True)
        else:
            sub.add_argument("--key", type=Path, required=True)
            sub.add_argument("--out", type=Path, required=True)
            if op == "uninstall":
                sub.add_argument("names", nargs="+")
            else:
                sub.add_argument("manifests", type=Path, nargs="+")
    a = parser.parse_args()
    if a.op == "keygen":
        generate(a.private, a.public)
        print("Keep the private key outside your source and release folders.")
        return
    trust = a.public.read_bytes() if a.op == "list" else public_key(a.key)
    table = {}
    if a.op != "create":
        if a.disk.is_symlink() or not a.disk.is_file() or a.disk.stat().st_size > MAX_DISK:
            raise ValueError("expected a regular application disk")
        table = {item.name: item for item in decode(a.disk.read_bytes(), trust)}
    if a.op == "uninstall":
        for name in a.names:
            if name not in table:
                raise ValueError(f"unknown application {name}")
            del table[name]
    elif a.op != "list":
        for path in a.manifests:
            item = read_app(path)
            if (item.name in table) != (a.op == "update"):
                raise ValueError(f"{item.name} cannot be changed with {a.op}")
            table[item.name] = item
    if a.op != "list":
        payload = encode(list(table.values()), a.key)
        decode(payload, trust)
        with a.out.open("xb") as out:
            out.write(payload)
    print("Signer SHA-256", sha(trust).hex())
    for app in table.values():
        print(f"{app.name:23} {app.version:12} {app.abi:12} {app.title}")


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, subprocess.CalledProcessError) as exc:
        raise SystemExit(str(exc)) from exc
